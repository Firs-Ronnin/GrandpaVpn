#include <csignal>
#include <cstdio>
#include <memory>

#include <QApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QTranslator>
#include <QMessageBox>
#include <QScopeGuard>
#include <QLocalSocket>
#include <QLocalServer>
#include <QThread>
#include <QDateTime>
#include <3rdparty/WinCommander.hpp>


#include "include/global/Configs.hpp"
#include "include/global/Logger.hpp"
#include "include/global/Notice.hpp"

#include "include/engine/EngineHost.h"
#include "include/engine/app/Bootstrap.h"
#include "include/engine/app/ConfigDump.h"
#include "include/engine/app/DataDirLock.h"
#include "include/engine/app/ExitCodes.h"
#include "include/engine/app/InstanceServer.h"
#include "include/engine/headless/HeadlessMain.h"
#include "include/sys/Process.hpp"
#include "include/sys/ServiceManager.hpp"
#include "include/ui/app/GuiStartup.h"
#include "include/ui/simple/Window.h"
#include "include/ui/mainwindow.h"
#include "include/stats/traffic/TrafficStatsManager.hpp"
#include "include/api/RPC.h"

#ifdef Q_OS_WIN
#include "include/sys/CoreElevation.hpp"
#include "include/sys/windows/MiniDump.h"
#include "include/sys/windows/eventHandler.h"
#include "include/sys/windows/WinVersion.h"
#include <qfontdatabase.h>
#include <windows.h>
#endif
#ifdef Q_OS_LINUX
#include <include/sys/linux/coreDump.h>
#include <qfontdatabase.h>
#endif
#ifdef Q_OS_UNIX
#include <QSocketNotifier>
#include <cerrno>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#endif
#ifdef Q_OS_MACOS
#include <QFileOpenEvent>
#endif

void signal_handler(int signum) {
    Q_UNUSED(signum)
    // The running teardown quits on its own; re-entering it from one of its nested loops would deadlock on mu_exit.
    if (Engine::Bootstrap::ExitInProgress()) return;
    if (auto *h = Engine::host()) h->shutdown();
    QCoreApplication::quit();
}

int main(int argc, char* argv[]) {
#ifdef Q_OS_WIN
    // The elevated grant helper: no logging, settings or UI.
    if (Sys::CoreElevation::IsHelperInvocation(argc, argv)) return Sys::CoreElevation::RunHelper(argc, argv);
    // Inno Setup checks this marker for updates and removal. DataDirLock still
    // controls single-instance hand-off, including independent data directories.
    const HANDLE installMarker = CreateMutexW(nullptr, FALSE, L"Local\\GrandpaVpn-BA12C185-3DA1-47C4-B67A-C510B8C67D0D");
    const auto releaseMarker = qScopeGuard([installMarker] { if (installMarker) CloseHandle(installMarker); });
#endif
    Logging::InstallQtMessageHandler();

    // Ahead of the crash handler: its MessageBoxW would hang a displayless run.
    auto launch = Engine::Bootstrap::PreScan(argc, argv);
#ifdef Q_OS_WIN
    if (launch.service) {
        if (!Sys::ServiceManager::StartServiceDispatcher()) {
            Engine::Bootstrap::AttachParentConsole();
            if (_fileno(stderr) >= 0) {
                std::fputs("--service: Throne was not started by the Windows Service Control Manager; install the service with "
                           "install-service.bat, or run without --service\n", stderr);
                std::fflush(stderr);
            }
            return Engine::ExitCode::Usage;
        }
        // Session 0 shows no window: --service alone runs headless too.
        if (launch.mode == Engine::Bootstrap::Mode::Gui) launch.mode = Engine::Bootstrap::Mode::Headless;
    }
#endif
    if (launch.mode == Engine::Bootstrap::Mode::DumpConfigs) return Engine::RunConfigDump(argc, argv);
    if (launch.mode == Engine::Bootstrap::Mode::Headless || launch.mode == Engine::Bootstrap::Mode::HeadlessClient) {
        const int code = Engine::RunHeadless(argc, argv, launch);
        // Last: once the SCM sees SERVICE_STOPPED it may kill this process and start the recovery instance.
        Sys::ServiceManager::NotifyStopped(code);
        return code;
    }

#ifdef Q_OS_WIN
    Windows_SetCrashHandler(Windows_WindowStationVisible());
#endif
#ifdef Q_OS_LINUX
    enable_core_dumps();
#endif

    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setQuitOnLastWindowClosed(false);
    QApplication a(argc, argv);

    Engine::Bootstrap::SetSoftwareNames();

    GuiStartup::InstallMacOpenEventFilter(a);
    GuiStartup::LoadEmojiFont();

    QStringList arguments = QApplication::arguments();
    const bool advanced = arguments.contains("--advanced");
    // Technical notices already go to the log. The simple UI translates failures into actions.
    SetNoticeSink([advanced](const Notice &n) { if (advanced) ShowPassiveWarning(n.title, n.text); });
    const Engine::Bootstrap::RelaunchParent relaunchParent(arguments);
    // Must run before the working directory moves below: argument paths may be relative to it.
    const QString launchDeeplink = advanced ? Deeplink_ExtractFromArgs(arguments) : QString();
    const QStringList launchFiles = advanced ? LaunchFiles_ExtractFromArgs(arguments, QDir::current()) : QStringList();

    QDir::setCurrent(QApplication::applicationDirPath());

    const auto dataDir = Engine::Bootstrap::ResolveDataDir(arguments, QDir(QCoreApplication::applicationDirPath()));
    const QDir &wd = dataDir.wd;
    Configs::SetBasePath(wd.absolutePath());

    const auto serverName = Engine::Bootstrap::InstanceServerName(wd);
    qDebug() << "server name: " << serverName;
    QStringList launchPayload;
    if (!launchDeeplink.isEmpty()) launchPayload << launchDeeplink;
    for (const auto &file : launchFiles) launchPayload << QUrl::fromLocalFile(file).toString();

    // Before the temp wipe and initDB: the owner of the lock owns the data dir.
    Engine::DataDirLock dataDirLock;
    using Engine::Bootstrap::ClaimOutcome;
    const auto claim = Engine::Bootstrap::ClaimDataDir(dataDirLock, dataDir, serverName, advanced ? "gui" : "simple",
                                                       launchPayload, relaunchParent);
    if (claim.outcome == ClaimOutcome::HandedOff) return 0;
    if (claim.outcome != ClaimOutcome::Owned) {
        std::fprintf(stderr, "GrandpaVpn: cannot open %s (owner PID %lld)\n", qPrintable(wd.absolutePath()), claim.ownerPid);
        if (!arguments.contains("-tray")) Grandpa::Window::showStartupProblem(claim.outcome);
        return claim.outcome == ClaimOutcome::LockFailed ? 1 : 0;
    }

    // Listening before initDB lets a second launch hand off while migrations run; its payload waits in the pending buffers.
    Engine::InstanceServer server(serverName, QLocalServer::WorldAccessOption);
    if (!server.listen()) {
        // Logging::Init has not run yet, so the file log never sees this.
        const QString error = QString("Failed to start the instance server %1: %2").arg(serverName, server.errorString());
        std::fputs(qPrintable(error + '\n'), stderr);
        Engine::Bootstrap::WarnDroppedPayload(launchPayload);
        QMessageBox::critical(nullptr, software_name, error);
        return 1;
    }
    // Not before this point: until the data dir is ours there is nothing to tear down, and the default action ends the waits above.
#ifdef Q_OS_UNIX
    Engine::Bootstrap::InstallTerminationHandlers(signal_handler);
#endif
    if (advanced) server.setHandlers(GuiStartup::HandleLaunchLine, [](QLocalSocket *) { MW_dialog_message(MwMessage::Raise, {}); });
    server.installQuitCleanup();

    try {
        Engine::Bootstrap::OpenDataDir(dataDir, arguments);
    } catch (const std::exception &e) {
        const QString error = Engine::Bootstrap::DescribeDatabaseFailure(dataDir, e).text;
        std::fputs(qPrintable(error + '\n'), stderr);
        QMessageBox::critical(nullptr, software_name, error);
        return 1;
    }
    if (!advanced) Configs::dataManager->settingsRepo->enterSimpleMode();
    Engine::Bootstrap::PrepareRuntime();

    LogThread = new QThread;
    LogThread->start();

    GuiStartup::SetupIconTheme();

#ifdef Q_OS_WIN
    if (advanced && GuiStartup::RelaunchElevatedIfNeeded(server, arguments, launchDeeplink, launchFiles)) return 0;
    if (!advanced) Sys::CoreElevation::CurrentStatus();
#endif

    if (Configs::dataManager->settingsRepo->start_minimal) Configs::dataManager->settingsRepo->flag_tray = true;
    // Without a tray icon a hidden window has no way back, so autostart's -tray is dropped too.
    if (Configs::dataManager->settingsRepo->disable_tray) Configs::dataManager->settingsRepo->flag_tray = false;

    GuiStartup::LoadTranslator();

    // Must follow the single-instance check: opening the log earlier moves the running instance's file away and fakes a crash marker.
    Engine::Bootstrap::StartLogging(dataDir);
    GuiStartup::InstallSessionEndHooks(a, signal_handler);

    API::defaultClient = new API::Client();

    Configs_sys::SetIsolatedChildren(true);
    std::unique_ptr<Grandpa::Window> simple;
    if (advanced) {
        Engine::EngineHost::create();
        auto *window = UI_InitMainWindow();
        Engine::host()->init(window, window);
        GuiStartup::WarnAboutHeadless();
    } else {
        auto *host = Engine::EngineHost::create({.simple = true, .resume = false, .systemProxy = false,
                                                 .blockingPrivilegeCheck = false, .exitCountryLookup = false});
        simple = std::make_unique<Grandpa::Window>(host);
        server.setHandlers([](QLocalSocket *, const QString &) {},
                           [window = simple.get()](QLocalSocket *) { window->present(); });
        QObject::connect(&a, &QCoreApplication::aboutToQuit, simple.get(), &Grandpa::Window::shutdown);
        host->init(simple.get(), nullptr, Engine::EngineHost::BootStart{});
        simple->present();
    }

    Configs::dataManager->RunDeferredMaintenance();

    if (Logging::PreviousSessionCrashed()) {
        MW_show_log(QObject::tr("[Warn] Throne did not shut down cleanly last time. "
                                "Diagnostics were saved to: %1").arg(Logging::LogDir()));
    }

    // The Flush calls replay whatever arrived before the window existed (e.g. a macOS FileOpen event).
    if (!launchDeeplink.isEmpty()) Deeplink_Submit(launchDeeplink);
    Deeplink_FlushPending();
    LaunchFiles_Submit(launchFiles);
    LaunchFiles_FlushPending();

#ifdef Q_OS_UNIX
    // Only right before exec(): a nested loop ahead of it would consume the signal while quit() is still a no-op.
    Engine::Bootstrap::ArmTerminationHandlers([] { signal_handler(0); });
#endif
    return QApplication::exec();
}
