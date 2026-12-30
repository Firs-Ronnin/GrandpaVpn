#pragma once

#include <QDir>
#include <QJsonObject>
#include <QSettings>

namespace Configs::SimpleMode {
    inline QSettings ids() {
        return QSettings(QDir::current().filePath("grandpa.ini"), QSettings::IniFormat);
    }

    // Values of SettingsValues::language. Kept apart from the setting of the advanced mode.
    constexpr int English = 1;
    constexpr int Russian = 4;

    inline int language(const QDir &config = QDir::current()) {
        const QSettings stored(config.filePath("grandpa.ini"), QSettings::IniFormat);
        return stored.value("language").toString() == QLatin1String("en") ? English : Russian;
    }

    inline void setLanguage(int language) {
        auto stored = ids();
        stored.setValue("language", language == English ? "en" : "ru");
        stored.sync();
    }

    inline bool dark() { return ids().value("theme").toString() == QLatin1String("dark"); }

    inline void setDark(bool dark) {
        auto stored = ids();
        stored.setValue("theme", dark ? "dark" : "light");
        stored.sync();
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
