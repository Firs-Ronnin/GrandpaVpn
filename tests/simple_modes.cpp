#include "include/database/SimpleMode.h"
#include "include/engine/app/Bootstrap.h"
#include "include/engine/app/DataDirLock.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "Line %d: %s\n", __LINE__, #condition); return 1; } } while (false)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto previous = QDir::currentPath();
    CHECK(QDir::setCurrent(dir.path()));
    const auto restore = qScopeGuard([&] { QDir::setCurrent(previous); });

    using namespace Engine::Bootstrap;
    using Lock = Engine::DataDirLock;
    Lock first, second;
    CHECK(first.tryAcquire(dir.path(), "simple") == Lock::Result::Acquired);
    CHECK(second.tryAcquire(dir.path(), "gui") == Lock::Result::Busy);
    CHECK(!second.isHeld());
    const auto owner = [&] { return Lock::ReadOwner(dir.path()).value("mode").toString(); };
    CHECK(guiLaunch("simple", owner()) == GuiLaunch::Forward);
    CHECK(guiLaunch("gui", owner()) == GuiLaunch::DifferentMode);
    first.release();
    CHECK(second.tryAcquire(dir.path(), "gui") == Lock::Result::Acquired);
    CHECK(guiLaunch("simple", owner()) == GuiLaunch::DifferentMode);
    CHECK(guiLaunch("gui", owner()) == GuiLaunch::Forward);
    CHECK(guiLaunch("gui", "headless") == GuiLaunch::Background);
    CHECK(guiLaunch("simple", "") == GuiLaunch::Wait);
    CHECK(first.tryAcquire(dir.filePath("missing"), "simple") == Lock::Result::Failed);
    CHECK(!first.isHeld());

    using namespace Configs::SimpleMode;
    const QJsonObject baseline{{"interrupt_on_switch", false}, {"pinned_id", -1}, {"gids", QJsonArray{2}}};
    auto live = baseline;
    live["pool"] = QJsonArray{12, 14};
    live["last_built"] = QJsonArray{12};
    live["last_built_at"] = 100;
    live["pool_ranked_at"] = 99;
    CHECK(selectorSettings(live) == baseline);
    const QJsonObject edits{{"interrupt_on_switch", true}, {"pinned_id", 14}, {"gids", QJsonArray{3}},
                            {"name_filter", "abc"}, {"balance", true}, {"strategy", "priority"}, {"test_url", "custom"}};
    for (auto it = edits.begin(); it != edits.end(); ++it) {
        auto edited = live;
        edited.insert(it.key(), it.value());
        CHECK(selectorSettings(edited) != baseline);
    }

    auto hints = ids();
    for (auto key : {"subscription", "selector", "group", "route"}) hints.setValue(key, 1);
    hints.sync();
    CHECK(hints.status() == QSettings::NoError);
    afterRestore(false, true);
    CHECK(!hints.contains("route") && hints.contains("subscription") && hints.contains("selector") && hints.contains("group"));
    hints.setValue("route", 7);
    afterRestore(true, false);
    CHECK(hints.value("route").toInt() == 7 && hints.allKeys().size() == 1);
    CHECK(language() == Russian);
    setLanguage(English);
    CHECK(language() == English && language(QDir(dir.path())) == English);
    afterRestore(true, true);
    CHECK(language() == English);
    setLanguage(Russian);
    CHECK(language() == Russian && language(QDir(dir.filePath("missing"))) == Russian);
    return 0;
}
