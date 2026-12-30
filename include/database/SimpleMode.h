#pragma once

#include <QDir>
#include <QJsonObject>
#include <QSettings>

namespace Configs::SimpleMode {
    inline QSettings ids() {
        return QSettings(QDir::current().filePath("grandpa.ini"), QSettings::IniFormat);
    }

    // Archive restores can reuse numeric IDs for unrelated records.
    inline void afterRestore(bool profiles, bool routes) {
        auto hints = ids();
        if (profiles) {
            hints.remove("subscription");
            hints.remove("group");
            hints.remove("selector");
        }
        if (routes) hints.remove("route");
        hints.sync();
    }

    // Ranking and the last build change during normal operation. A pin, filters,
    // strategy or any other edit belongs to the user, even on a former service profile.
    inline QJsonObject selectorSettings(QJsonObject json) {
        for (const auto key : {"pool", "pool_ranked_at", "last_built", "last_built_at"}) json.remove(key);
        return json;
    }
}
