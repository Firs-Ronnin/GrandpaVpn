#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QWinEventNotifier>
#include <windows.h>

namespace Sys {
    // One marker per installation, independent of the client's data directory.
    // All clients share the manual-reset event with script/windows_installer.iss.
    class InstallSession final {
        Q_DISABLE_COPY_MOVE(InstallSession)
        HANDLE marker_ = nullptr;
        HANDLE stop_ = nullptr;
        QWinEventNotifier notifier_;

    public:
        InstallSession() {
            const QSettings settings(QStringLiteral("HKEY_CURRENT_USER\\Software\\GrandpaVpn"), QSettings::NativeFormat);
            const auto path = settings.value(QStringLiteral("InstallPath")).toString();
            if (path.isEmpty() || QDir(path) != QDir(QCoreApplication::applicationDirPath())) return;

            marker_ = CreateMutexW(nullptr, FALSE, L"Local\\GrandpaVpn-BA12C185-3DA1-47C4-B67A-C510B8C67D0D");
            stop_ = CreateEventW(nullptr, TRUE, FALSE, L"Local\\GrandpaVpn-Uninstall-BA12C185-3DA1-47C4-B67A-C510B8C67D0D");
        }

        ~InstallSession() {
            notifier_.setEnabled(false);
            if (stop_) CloseHandle(stop_);
            if (marker_) CloseHandle(marker_);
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
