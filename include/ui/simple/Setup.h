#pragma once

#include <QList>
#include <QSettings>
#include <QUrl>
#include <functional>

namespace Grandpa {
    struct Target {
        int profile = -1;
        int route = -1;
        int subscription = -1;
    };

    // Only the host is passed to the window. Never expose the URL or provider messages.
    struct SubscriptionInfo {
        QString host;
        int servers = 0;
        qint64 updated = 0;
        qint64 expires = 0;
        qint64 remaining = -1;
    };

    // All operations on the main thread. The INI stores repository IDs only.
    class Setup {
    public:
        Setup();
        static QUrl subscriptionUrl(const QString &input) {
            const QUrl url(input.trimmed(), QUrl::StrictMode);
            if (!url.isValid() || url.host().isEmpty() ||
                (url.scheme() != "https" && url.scheme() != "http")) return {};
            return url;
        }
        int subscription() const;
        SubscriptionInfo info() const;
        bool sameSubscription(const QString &url) const;
        void stageSubscription(const QString &url, const std::function<void(int)> &done);
        void candidates(int gid, const std::function<void(const QList<int> &)> &done);
        bool activate(int gid);
        void discard(int gid);
        Target prepare();

    private:
        QSettings ids_;
        int ensureRoute();
    };
}
