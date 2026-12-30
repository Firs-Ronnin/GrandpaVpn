#include "include/ui/simple/Window.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QStyleHints>
#include <QSystemTrayIcon>
#include <QTranslator>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include "include/sys/windows/InstallSession.h"
#endif

#include "include/database/SimpleMode.h"
#include "include/engine/EngineHost.h"
#include "include/global/Configs.hpp"
#include "include/global/Utils.hpp"
#include "include/sys/AutoRun.hpp"
#include "include/ui/app/GuiStartup.h"
#include "include/ui/profile/dialog_vpn_auth.h"

namespace Grandpa {
    void Window::showStartupProblem(Engine::Bootstrap::ClaimOutcome outcome, const QDir &config) {
        // The database belongs to the running instance. The language of the simple mode is outside it.
        QTranslator translator;
        if (Configs::SimpleMode::language(config) == Configs::SimpleMode::Russian &&
            translator.load(QStringLiteral(":/translations/ru_RU.qm"))) QCoreApplication::installTranslator(&translator);
        using Engine::Bootstrap::ClaimOutcome;
        QString message;
        if (outcome == ClaimOutcome::OtherInterface) {
            message = tr("GrandpaVpn is already open in another mode. Choose Exit from its tray menu, then try again.");
        } else if (outcome == ClaimOutcome::HeldByHeadless) {
            message = tr("GrandpaVpn is running in the background. Stop the service before opening the window.");
        } else {
            message = tr("Could not open the settings folder. Close other copies of GrandpaVpn and check folder permissions.");
        }
        QMessageBox::information(nullptr, QStringLiteral("GrandpaVpn"), message);
    }

    Window::Window(Engine::EngineHost *host) : host_(host), controller_(host) {
        setWindowIcon(QIcon(":/Throne/Throne.png"));
        tray_ = new QSystemTrayIcon(windowIcon(), this);
        auto *menu = new QMenu(this);
        openAction_ = menu->addAction(tr("Open GrandpaVpn"), this, &Window::present);
        exitAction_ = menu->addAction(tr("Exit"), this, &Window::exitFromTray);
        tray_->setContextMenu(menu);
        connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason why) {
            if (why == QSystemTrayIcon::Trigger || why == QSystemTrayIcon::DoubleClick) present();
        });
        // At sign-in the taskbar may not be ready yet. Qt adds the icon when it is.
        tray_->show();

        connect(&controller_, &Controller::changed, this, &Window::refresh);
        connect(this, &Panel::toggleRequested, &controller_, &Controller::toggle);
        connect(this, &Panel::subscriptionRequested, &controller_, &Controller::addSubscription);
        connect(this, &Panel::managementOpened, this, [this] {
            autostart_ = AutoRun_IsEnabled();
            refresh();
        });
        connect(this, &Panel::managementClosed, &controller_, &Controller::leaveSubscriptions);
        connect(this, &Panel::refreshRequested, &controller_, &Controller::refreshSubscription);
        connect(this, &Panel::replacementRequested, &controller_, &Controller::replaceSubscription);
        connect(this, &Panel::languageRequested, this, &Window::setEnglish);
        connect(this, &Panel::themeRequested, this, &Window::setDark);
        connect(this, &Panel::autostartRequested, this, &Window::setAutostart);
        connect(this, &Panel::managementOpened, &updater_, [this] { updater_.check(false); });
        connect(this, &Panel::updateRequested, &updater_, &Updater::proceed);
        connect(&updater_, &Updater::changed, this, &Window::refresh);
        connect(&updater_, &Updater::ready, this, &Window::installUpdate);
        setDark(Configs::SimpleMode::dark());
    }

    void Window::present() {
        if (closing_) return;
        background_ = false;
        showNormal();
        raise();
        activateWindow();
    }

    void Window::startInBackground() {
        if (!controller_.configured()) return present();
        winId(); // A hidden window needs a handle to be told about waking from sleep.
        background_ = true;
        controller_.connectAutomatically();
    }

    void Window::refresh() {
        if (closing_) return;
        setState({.phase = controller_.phase(), .configured = controller_.configured(),
                  .importing = controller_.importing(), .granting = controller_.granting(),
                  .waitingForNetwork = controller_.waitingForNetwork(), .guardFailed = guardFailed_,
                  .message = controller_.message(),
                  .subscription = managing() ? controller_.subscriptionInfo() : SubscriptionInfo{},
                  .subscriptionMessage = controller_.subscriptionMessage(), .refreshing = controller_.refreshing(),
                  .english = Configs::dataManager->settingsRepo->language == Configs::SimpleMode::English,
                  .dark = darkTheme_, .update = updater_.stage(), .version = updater_.version(), .canInstall = Updater::installed(),
                  .autostart = autostart_});
        tray_->setToolTip("GrandpaVpn · " + statusText());
        if (!background_) return;
        if (controller_.phase() == Session::Phase::Online) background_ = false;
        else if (controller_.phase() == Session::Phase::Failed || controller_.granting()) present();
    }

    void Window::setEnglish(bool english) {
        const int language = english ? Configs::SimpleMode::English : Configs::SimpleMode::Russian;
        Configs::SimpleMode::setLanguage(language);
        Configs::dataManager->settingsRepo->language = language;
        // Sends LanguageChange to every window.
        GuiStartup::LoadTranslator();
        refresh();
    }

    void Window::setDark(bool dark) {
        if (darkTheme_ != dark) Configs::SimpleMode::setDark(dark);
        darkTheme_ = dark;
        // For what Windows draws: the title bar, menus and scroll bars.
        qApp->styleHints()->setColorScheme(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
        refresh();
    }

    void Window::setAutostart(bool enabled) {
        const bool changed = AutoRun_SetEnabled(enabled);
        autostart_ = AutoRun_IsEnabled();
        refresh();
        if (!changed) QMessageBox::warning(this, windowTitle(), tr("Windows did not allow this setting to be changed."));
    }

    void Window::installUpdate([[maybe_unused]] const QString &installer) {
        if (closing_) return;
        present();
        if (QMessageBox::question(this, windowTitle(),
                                  tr("The update is ready. VPN will turn off and GrandpaVpn will reopen when it is installed. Install now?"),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes || closing_) return;
#ifdef Q_OS_WIN
        // The installer would reopen a client that has its own data folder with the default one.
        Sys::InstallSession::updateOnExit(installer, Configs::dataManager->settingsRepo->appdataDir.isEmpty());
#endif
        exitProgram(Engine::ExitReason::None, false);
    }

    void Window::changeEvent(QEvent *event) {
        Panel::changeEvent(event);
        if (event->type() != QEvent::LanguageChange) return;
        openAction_->setText(tr("Open GrandpaVpn"));
        exitAction_->setText(tr("Exit"));
        refresh();
    }

#ifdef Q_OS_WIN
    bool Window::nativeEvent(const QByteArray &type, void *message, qintptr *result) {
        const auto *event = static_cast<const MSG *>(message);
        if (event->message == WM_POWERBROADCAST && event->wParam == PBT_APMRESUMEAUTOMATIC)
            controller_.networkChanged();
        return QWidget::nativeEvent(type, message, result);
    }
#endif

    void Window::closeEvent(QCloseEvent *event) {
        if (closing_) {
            event->accept();
            return;
        }
        event->ignore();
        closeManagement();
        if (tray_->isVisible() && QSystemTrayIcon::isSystemTrayAvailable()) hide();
        else exitFromTray();
    }

    void Window::exitFromTray() {
        if (closing_) return;
        if (controller_.active()) {
            present();
            if (QMessageBox::question(this, windowTitle(), tr("Turn VPN off and exit?"),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        }
        exitProgram(Engine::ExitReason::None, false);
    }

    void Window::shutdown() {
        if (closing_) return;
        closing_ = true;
        controller_.shutdown();
        tray_->hide();
        hide();
        host_->shutdown(false);
        host_->detachFrontEnd();
    }

    void Window::exitProgram(Engine::ExitReason reason, bool) {
        if (closing_) return;
        shutdown();
        if (reason == Engine::ExitReason::Restart) {
            auto args = LaunchArgs_WithoutPayload(QCoreApplication::arguments()).mid(1);
            args.removeAll("-tray"); // This is not a sign-in to Windows.
            args << QString("-wait_pid=%1").arg(QCoreApplication::applicationPid());
            QProcess::startDetached(QCoreApplication::applicationFilePath(), args, QCoreApplication::applicationDirPath());
        }
        QCoreApplication::quit();
    }

    void Window::killSwitchProblem() { guardFailed_ = true; refresh(); }
    void Window::killSwitchProblemResolved() { guardFailed_ = false; refresh(); }

    void Window::strictRouteUnavailable(const QString &) {
        if (!closing_) showHint(tr("Windows could not apply all network rules."));
    }

    bool Window::vpnPromptOpen() const { return auth_ && auth_->isVisible(); }

    void Window::showAuth(DialogVpnAuth *dialog) {
        auth_ = dialog;
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        present();
        dialog->open();
    }

    void Window::vpnChallenge(const VpnAuthChallenge &challenge) {
        showAuth(new DialogVpnAuth(this, host_->vpnAuth(), challenge));
    }

    void Window::vpnCredentialsRejected(int, const VpnAuthChallenge &challenge,
                                       const std::function<void(const QString &, const QString &)> &retry) {
        auto *dialog = new DialogVpnAuth(this, host_->vpnAuth(), challenge, true);
        const auto serial = controller_.serial();
        connect(dialog, &QDialog::accepted, this, [this, dialog, serial, retry] {
            if (!closing_ && serial && controller_.serial() == serial)
                retry(dialog->enteredUsername(), dialog->enteredPassword());
        });
        showAuth(dialog);
    }

    void Window::offerVpnSignInRestart(const QString &, const QString &, std::function<void(bool)> done) {
        done(false);
        if (!closing_) showHint(tr("Sign-in failed. Turn VPN off and try again."));
    }

    void Window::vpnChallengesCleared() { if (auth_) auth_->close(); }
}
