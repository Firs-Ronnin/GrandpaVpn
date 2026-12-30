#pragma once

#include <QSettings>
#include <QUrl>
#include <functional>

namespace Grandpa {
    struct Target {
        int profile = -1;
        int route = -1;
        int subscription = -1;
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
        void addSubscription(const QString &url, const std::function<void(bool)> &done);
        Target prepare();

    private:
        QSettings ids_;
        int ensureRoute();
    };
}
