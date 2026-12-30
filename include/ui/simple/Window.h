#pragma once

#include <QDir>
#include <QPointer>
#include "include/ui/simple/Panel.h"
#include "include/engine/EnginePolicy.h"
#include "include/engine/app/Bootstrap.h"
#include "include/ui/simple/Controller.h"
#include "include/ui/simple/Updater.h"

class DialogVpnAuth;
class QAction;
class QSystemTrayIcon;

namespace Grandpa {
    class Window final : public Panel, public Engine::EnginePolicy {
        Q_OBJECT
    public:
        explicit Window(Engine::EngineHost *host);
        static void showStartupProblem(Engine::Bootstrap::ClaimOutcome outcome, const QDir &config);
        void present();
        // After signing in to Windows: stays in the tray unless the user is needed.
        void startInBackground();
        void shutdown();

    protected:
        void closeEvent(QCloseEvent *event) override;
        void changeEvent(QEvent *event) override;
#ifdef Q_OS_WIN
        bool nativeEvent(const QByteArray &type, void *message, qintptr *result) override;
#endif

    private:
        void refresh();
        void exitFromTray();
        void setEnglish(bool english);
        void setDark(bool dark);
        void setAutostart(bool enabled);
        void installUpdate(const QString &installer);
        void showAuth(DialogVpnAuth *dialog);

        // Technical failures go to the controller via startFinished. Never open a second
        // settings dialog or automatically retry a stopped request from an engine callback.
        void geoAssetMissingCategory(const QString &, const QString &, const QString &) override {}
        void confirmGeoAssetDownload(const QString &, std::function<void(bool)> done) override { done(false); }
        void geoAssetDownloadFinished(const QString &) override {}
        void killSwitchProblem() override;
        void killSwitchProblemResolved() override;
        void extraCoreNotPermitted() override {}
        void startFailed(const Engine::StartRequest &, Engine::StartOutcome, const QString &, const QString &) override {}
        void strictRouteUnavailable(const QString &) override;
        void offerCoreReset(const QString &, std::function<void(bool)> done) override { done(false); }
        void offerLeftoverTunAdapterRetry(const QString &, std::function<void(bool)> done) override { done(false); }
        Engine::SlowOperation slowOperation(Engine::SlowOperationKind, int) override { return {}; }
        bool requestCorePrivileges(bool) override { controller_.requestGrant(); return false; }
        void systemProxyNeedsMixedInbound() override {}
        bool vpnPromptOpen() const override;
        void vpnChallenge(const VpnAuthChallenge &challenge) override;
        void vpnCredentialsRejected(int, const VpnAuthChallenge &challenge,
                                    const std::function<void(const QString &, const QString &)> &retry) override;
        void offerVpnSignInRestart(const QString &, const QString &, std::function<void(bool)> done) override;
        void vpnChallengesCleared() override;
        void settingsNeedTunRestart() override {}
        bool confirmRestartProgram() override { return false; }
        void testSessionBusy(const QString &) override {}
        void exitProgram(Engine::ExitReason reason, bool unattended) override;

        Engine::EngineHost *host_;
        Controller controller_;
        Updater updater_;
        QSystemTrayIcon *tray_;
        QAction *openAction_, *exitAction_;
        QPointer<DialogVpnAuth> auth_;
        bool closing_ = false;
        bool guardFailed_ = false;
        bool background_ = false;
        bool autostart_ = false;
        bool darkTheme_ = false;
    };
}
