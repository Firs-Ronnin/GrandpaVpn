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
        QString message() const { return message_; }

        void addSubscription(const QString &url);
        void toggle();
        void requestGrant();
        void networkChanged();
        void shutdown();

    signals:
        void changed();

    private:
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
        QString message_;
        bool configured_ = false;
        bool importing_ = false;
        bool granting_ = false;
        bool grantAttempted_ = false;
        bool needGeoIp_ = false;
        bool needGeoSite_ = false;
        bool closing_ = false;
    };
}
