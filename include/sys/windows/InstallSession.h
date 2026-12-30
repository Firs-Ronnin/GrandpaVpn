#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QWinEventNotifier>
#include <windows.h>
#include "include/sys/windows/RegistryRead.h"

namespace Sys {
    // One marker per installation, independent of the client's data directory.
    // All clients share the manual-reset event with script/windows_installer.iss.
    class InstallSession final {
        Q_DISABLE_COPY_MOVE(InstallSession)
        HANDLE marker_ = nullptr;
        HANDLE stop_ = nullptr;
        QWinEventNotifier notifier_;
        inline static QString update_;
        inline static bool relaunch_ = false;

    public:
        static bool installed() {
            const auto path = QString::fromStdWString(readRegistryString(HKEY_CURRENT_USER, L"Software\\GrandpaVpn", L"InstallPath"));
            return !path.isEmpty() && QDir(path) == QDir(QCoreApplication::applicationDirPath());
        }

        // Starts this installer once the client has shut down. The caller then exits as usual.
        // relaunch opens the client with the default data folder afterwards.
        static void updateOnExit(const QString &installer, bool relaunch) {
            update_ = installer;
            relaunch_ = relaunch;
        }

        InstallSession() {
            if (!installed()) return;

            marker_ = CreateMutexW(nullptr, FALSE, L"Local\\GrandpaVpn-BA12C185-3DA1-47C4-B67A-C510B8C67D0D");
            stop_ = CreateEventW(nullptr, TRUE, FALSE, L"Local\\GrandpaVpn-Uninstall-BA12C185-3DA1-47C4-B67A-C510B8C67D0D");
        }

        ~InstallSession() {
            notifier_.setEnabled(false);
            if (stop_) CloseHandle(stop_);
            if (marker_) CloseHandle(marker_);
            // Only now: the installer refuses to run while the marker exists. It shows its own errors.
            if (update_.isEmpty()) return;
            QStringList options{"/SILENT", "/NORESTART"};
            if (relaunch_) options << "/relaunch=1";
            QProcess::startDetached(update_, options);
        }

        bool uninstalling() const {
            return stop_ && WaitForSingleObject(stop_, 0) == WAIT_OBJECT_0;
        }

        // Arm just before exec() so a nested startup loop cannot consume a quit request.
        template<typename Callback>
        void watch(Callback onUninstall) {
            if (!stop_) return;
            QObject::connect(&notifier_, &QWinEventNotifier::activated, &notifier_, [this, onUninstall] {
                notifier_.setEnabled(false);
                onUninstall();
            });
            notifier_.setHandle(stop_);
            notifier_.setEnabled(true);
        }
    };
}
