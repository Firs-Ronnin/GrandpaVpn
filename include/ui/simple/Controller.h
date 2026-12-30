#pragma once

#include <QObject>
#include <QElapsedTimer>
#include <QTimer>
#include "include/ui/simple/Session.h"
#include "include/ui/simple/Recovery.h"
#include "include/ui/simple/Setup.h"

namespace Engine { class EngineHost; }
namespace Stats { struct AutoSelectorView; }

namespace Grandpa {
    class Controller final : public QObject {
        Q_OBJECT
    public:
        explicit Controller(Engine::EngineHost *host);
        Session::Phase phase() const { return session_.phase(); }
        Session::Serial serial() const { return session_.serial(); }
        bool active() const { return session_.wantsVpn() || phase() == Session::Phase::Stopping; }
        bool configured() const { return configured_; }
        bool importing() const { return importing_; }
        bool granting() const { return granting_; }
        bool waitingForNetwork() const { return recovery_.issue() == Recovery::Issue::Offline; }
        QString message() const { return translated(message_); }
        SubscriptionInfo subscriptionInfo() const { return setup_.info(); }
        QString subscriptionMessage() const { return translated(subscriptionMessage_); }
        bool refreshing() const { return refreshing_; }

        void addSubscription(const QString &url);
        void refreshSubscription();
        void replaceSubscription(const QString &url);
        void leaveSubscriptions();
        void toggle();
        // Turns the VPN on once. Without any network it waits for one first.
        void connectAutomatically();
        void requestGrant();
        void networkChanged();
        void shutdown();

    signals:
        void changed();

    private:
        static QString translated(const QString &source) {
            return source.isEmpty() ? QString() : tr(source.toUtf8().constData());
        }
        void probeSubscription(quint64 attempt, int gid, const QList<int> &remaining);
        void finishReplacement(quint64 attempt, int gid, bool passed);
        void connectWhenOnline();
        void prepare();
        void downloadAssets(Session::Serial serial, int profile, const QString &error);
        void checkDownload();
        void observe();
        void stop(const QString &error = {});
        void updateRecovery(bool live);
        QString recoveryMessage(bool failed) const;
        void compareSpeeds(const Stats::AutoSelectorView &view);

        Engine::EngineHost *host_;
        Session session_;
        Recovery recovery_;
        QElapsedTimer recoveryClock_;
        int subscriptionId_ = -1;
        int selectedId_ = -1;
        quint64 selectedBuild_ = 0;
        Setup setup_;
        QTimer poll_, deadline_;
        QElapsedTimer speedClock_;
        qint64 speedEpoch_ = 0;
        bool speedRequested_ = false;
        // Source strings. Translated on reading so that they follow a language change.
        QString message_;
        QString subscriptionMessage_;
        quint64 replacement_ = 0;
        bool refreshing_ = false;
        bool triedProbeAssets_ = false;
        bool configured_ = false;
        bool importing_ = false;
        bool granting_ = false;
        bool grantAttempted_ = false;
        bool needGeoIp_ = false;
        bool needGeoSite_ = false;
        bool autoConnect_ = false;
        bool closing_ = false;
    };
}
