#include "include/ui/simple/Panel.h"
#include "include/ui/simple/Setup.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPushButton>
#include <QShortcut>
#include <QTimer>
#include <QTranslator>
#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "Line %d: %s\n", __LINE__, #condition); return 1; } } while (false)

using Grandpa::Panel;
using Phase = Grandpa::Session::Phase;

static bool fits(Panel &panel, QAbstractButton *button) {
    QApplication::processEvents();
    const auto bounds = button->fontMetrics().boundingRect(QRect(0, 0, 184, 70),
                                                           Qt::AlignCenter | Qt::TextWordWrap, button->text());
    if (bounds.width() > 184 || bounds.height() > 70) return false;
    for (auto *label : panel.findChildren<QLabel *>()) {
        if (label->isVisible() && (label->heightForWidth(label->width()) > label->height() ||
                                   !panel.rect().contains(label->geometry()))) return false;
    }
    return panel.rect().contains(button->geometry()) && button->accessibleName() == button->text() &&
           button->accessibleDescription().contains(panel.statusText());
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    CHECK(argc == 4);
    QLocale::setDefault(QLocale(QString::fromUtf8(argv[3])));
    QTranslator russian, extended;
    CHECK(russian.load(QString::fromLocal8Bit(argv[1])) && app.installTranslator(&russian));
    const QString folder = "panel-checks/" + QLocale().name() + "/";
    CHECK(QDir().mkpath(folder));
    Panel panel;
    panel.setAttribute(Qt::WA_DontShowOnScreen);
    panel.show();
    auto *button = panel.findChild<QAbstractButton *>("primary");
    auto *link = panel.findChild<QLineEdit *>("subscription");
    CHECK(button && link && link->echoMode() == QLineEdit::Password);
    CHECK(panel.findChildren<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly).size() == 1);
    CHECK(panel.statusText() == "Добавьте подписку" && button->text() == "Вставить ссылку");
    CHECK(link->isVisible() && fits(panel, button));
    CHECK(panel.grab().save(folder + "setup.png"));
    // No empty band under the content, and no space reserved for the hidden settings.
    CHECK(panel.height() == panel.minimumHeight() && panel.height() < 590);
    int toggles = 0, imports = 0;
    QString submitted;
    QObject::connect(&panel, &Panel::toggleRequested, [&] { ++toggles; });
    QObject::connect(&panel, &Panel::subscriptionRequested, [&](const QString &url) { ++imports; submitted = url; });
    link->setText("bad-link");
    CHECK(button->text() == "Добавить");
    button->click();
    button->click();
    CHECK(imports == 1 && submitted == "bad-link" && link->text().isEmpty() && toggles == 0);
    CHECK(Grandpa::Setup::subscriptionUrl(submitted).isEmpty());
    for (const auto *invalid : {"", "  ", "file:///C:/test", "https:///no-host", "http://bad host/", "ftp://example.invalid"}) {
        CHECK(Grandpa::Setup::subscriptionUrl(invalid).isEmpty());
    }
    panel.setState({.importing = true});
    CHECK(!link->isEnabled() && !button->isEnabled());
    panel.setState({.message = QCoreApplication::translate("Grandpa::Controller",
        "Could not load the subscription. Check the link and your internet connection.")});
    CHECK(link->isEnabled() && button->accessibleDescription().contains("Не удалось загрузить подписку"));
    QEventLoop wait;
    QTimer::singleShot(800, &wait, &QEventLoop::quit);
    wait.exec();
    CHECK(button->isEnabled());
    link->setText("https://example.invalid/sub");
    link->returnPressed();
    CHECK(imports == 2 && submitted == "https://example.invalid/sub" && toggles == 0);
    CHECK(Grandpa::Setup::subscriptionUrl(submitted).host() == "example.invalid");
    CHECK(Grandpa::Setup::subscriptionUrl("  http://example.invalid/sub?key=1  ").query() == "key=1");

    Panel main;
    main.setAttribute(Qt::WA_DontShowOnScreen);
    main.show();
    button = main.findChild<QAbstractButton *>("primary");
    CHECK(button);
    QObject::connect(&main, &Panel::toggleRequested, [&] { ++toggles; });
    struct Case { Phase phase; bool offline; const char *status; const char *action; bool enabled; const char *name; };
    const Case cases[] = {
        {Phase::Off, false, "VPN выключен", "Включить VPN", true, "off"},
        {Phase::Preparing, false, "Подключаемся…", "Подождите…", false, "preparing"},
        {Phase::Starting, false, "Выбираем сервер…", "Подождите…", false, "starting"},
        {Phase::Downloading, false, "Загружаем файлы…", "Отмена", true, "downloading"},
        {Phase::Online, false, "VPN включён", "Выключить VPN", true, "online"},
        {Phase::Recovering, false, "Подключаемся заново…", "Выключить VPN", true, "recovering"},
        {Phase::Recovering, true, "Ждём интернет…", "Выключить VPN", true, "offline"},
        {Phase::Stopping, false, "Выключаем VPN…", "Подождите…", false, "stopping"},
        {Phase::Failed, false, "VPN выключен", "Повторить", true, "failed"},
    };
    for (const auto &c : cases) {
        main.setState({.phase = c.phase, .configured = true, .granting = c.phase == Phase::Preparing,
                       .waitingForNetwork = c.offline});
        CHECK(!main.findChild<QLineEdit *>("subscription")->isVisible());
        CHECK(main.statusText() == QString::fromUtf8(c.status) && button->text() == QString::fromUtf8(c.action));
        CHECK(button->isEnabled() == c.enabled && fits(main, button));
        if (!c.enabled) button->click();
        CHECK(toggles == 0 && main.grab().save(folder + c.name + ".png"));
    }
    for (auto phase : {Phase::Off, Phase::Starting, Phase::Online}) {
        main.setState({.phase = phase, .configured = true, .dark = true});
        CHECK(fits(main, button));
        CHECK(main.grab().save(folder + QString("dark-%1.png").arg(int(phase))));
    }
    main.setState({.configured = true});
    // The title gesture and keyboard shortcut must never toggle the VPN.
    auto *brand = main.findChild<QLabel *>("brand");
    auto *details = main.findChild<QLabel *>("subscriptionDetails");
    auto *update = main.findChild<QPushButton *>("updateSubscription");
    auto *replace = main.findChild<QPushButton *>("replaceSubscription");
    auto *back = main.findChild<QPushButton *>("goBack");
    auto *candidate = main.findChild<QLineEdit *>("replacementLink");
    CHECK(brand && details && update && replace && back && candidate);
    CHECK(!candidate->isVisible() && candidate->echoMode() == QLineEdit::Password);
    const int mainHeight = main.height();
    CHECK(mainHeight == main.minimumHeight() && mainHeight < 590);
    int updates = 0, replacements = 0, closed = 0;
    QObject::connect(&main, &Panel::refreshRequested, [&] { ++updates; });
    QObject::connect(&main, &Panel::replacementRequested, [&](const QString &url) { ++replacements; submitted = url; });
    QObject::connect(&main, &Panel::managementClosed, [&] { ++closed; });
    auto tap = [&] {
        const auto center = brand->rect().center();
        QMouseEvent release(QEvent::MouseButtonRelease, center, brand->mapToGlobal(center),
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(brand, &release);
    };
    Panel::State account{.configured = true, .subscription = {"provider.invalid", 24, 1782300000, 1893500000, 12500000000LL}};
    main.setState(account);
    tap();
    tap();
    CHECK(!main.managing() && button->isVisible());
    tap();
    QApplication::processEvents();
    CHECK(main.height() == main.minimumHeight());
    CHECK(main.managing() && !button->isVisible() && update->isVisible() && replace->isEnabled());
    CHECK(details->text().contains("provider.invalid") && details->text().contains("24"));
    CHECK(details->text().contains("Осталось трафика") && details->text().contains("Действует до"));
    CHECK(main.grab().save(folder + "subscription.png"));
    account.dark = true;
    main.setState(account);
    CHECK(main.grab().save(folder + "dark-subscription.png"));
    account.dark = false;
    main.setState(account);
    // The button shows the state that Windows confirmed, not the one that was asked for.
    auto *autostart = main.findChild<QPushButton *>("autostart");
    CHECK(autostart && autostart->isVisible() && autostart->text() == "Включать VPN вместе с Windows: нет");
    int requests = 0;
    bool wanted = false;
    QObject::connect(&main, &Panel::autostartRequested, [&](bool enabled) { ++requests; wanted = enabled; });
    autostart->click();
    CHECK(requests == 1 && wanted && autostart->text().endsWith("нет"));
    account.autostart = true;
    main.setState(account);
    CHECK(autostart->text() == "Включать VPN вместе с Windows: да");
    autostart->click();
    CHECK(requests == 2 && !wanted);
    update->click();
    CHECK(updates == 1);
    account.refreshing = true;
    main.setState(account);
    CHECK(!update->isEnabled() && !replace->isEnabled());
    account.refreshing = false;
    account.subscription.remaining = -1;
    account.subscription.expires = 0;
    main.setState(account);
    CHECK(!details->text().contains("Осталось трафика") && !details->text().contains("Действует до"));
    replace->click();
    CHECK(!autostart->isVisible());
    CHECK(candidate->isVisible() && update->text() == "Вставить ссылку" && !replace->isEnabled());
    replace->click();
    CHECK(replacements == 0);
    candidate->setText("https://provider.invalid/private-token");
    CHECK(replace->text() == "Проверить и сменить");
    CHECK(main.grab().save(folder + "replacement.png"));
    back->click();
    CHECK(main.managing() && candidate->text().isEmpty() && replacements == 0);
    replace->click();
    candidate->setText("https://example.invalid/private-token");
    replace->click();
    CHECK(replacements == 1 && submitted == "https://example.invalid/private-token");
    CHECK(candidate->text().isEmpty() && !candidate->isVisible());
    for (auto *label : main.findChildren<QLabel *>()) CHECK(!label->text().contains("private-token"));
    account.importing = true;
    main.setState(account);
    CHECK(!replace->isEnabled() && !update->isEnabled() && back->text() == "Отмена");
    back->click();
    CHECK(closed == 1 && !main.managing() && button->isVisible() && toggles == 0);
    CHECK(main.height() == mainHeight);
    auto *shortcut = main.findChild<QShortcut *>(QString(), Qt::FindDirectChildrenOnly);
    CHECK(shortcut && shortcut->key() == QKeySequence("Ctrl+Shift+S"));
    main.setState({.phase = Phase::Online, .configured = true, .subscription = account.subscription});
    shortcut->activated();
    CHECK(main.managing() && update->isEnabled() && !replace->isEnabled());
    back->click();
    CHECK(!main.managing() && toggles == 0 && closed == 2);
    main.setState({.phase = Phase::Starting, .configured = true});
    shortcut->activated();
    CHECK(!main.managing());

    // The language can be changed before the first subscription and applies at once.
    Panel fresh;
    fresh.setAttribute(Qt::WA_DontShowOnScreen);
    fresh.show();
    auto *toRussian = fresh.findChild<QPushButton *>("languageRussian");
    auto *toEnglish = fresh.findChild<QPushButton *>("languageEnglish");
    CHECK(toRussian && toEnglish);
    // The update button appears only when there is something to do.
    auto *upgrade = fresh.findChild<QPushButton *>("updateApp");
    auto *version = fresh.findChild<QLabel *>("version");
    CHECK(upgrade && version);
    int upgrades = 0, switches = 0;
    QObject::connect(&fresh, &Panel::updateRequested, [&] { ++upgrades; });
    QObject::connect(&fresh, &Panel::languageRequested, [&](bool english) {
        ++switches;
        if (english) app.removeTranslator(&russian);
        else app.installTranslator(&russian);
        fresh.setState({.english = english});
    });
    fresh.findChild<QShortcut *>(QString(), Qt::FindDirectChildrenOnly)->activated();
    CHECK(fresh.managing() && toEnglish->isVisible() && toRussian->isChecked());
    CHECK(!fresh.findChild<QPushButton *>("updateSubscription")->isVisible());
    CHECK(!fresh.findChild<QPushButton *>("autostart")->isVisible());
    CHECK(fresh.grab().save(folder + "language.png"));
    // The theme applies at once, keeps the size and leaves no light background behind.
    auto *light = fresh.findChild<QPushButton *>("themeLight");
    auto *dark = fresh.findChild<QPushButton *>("themeDark");
    CHECK(light && dark && light->isChecked() && dark->text() == "Тёмная тема");
    int themes = 0;
    QObject::connect(&fresh, &Panel::themeRequested, [&](bool on) { ++themes; fresh.setState({.dark = on}); });
    const auto corner = [](Panel &window) { return window.grab().toImage().pixelColor(3, 3).lightness(); };
    const int lightHeight = fresh.height();
    CHECK(corner(fresh) > 200);
    light->click();
    CHECK(themes == 0);
    dark->click();
    QApplication::processEvents();
    CHECK(themes == 1 && dark->isChecked() && !light->isChecked() && toRussian->isChecked());
    CHECK(corner(fresh) < 60 && fresh.height() == lightHeight);
    CHECK(fresh.grab().save(folder + "dark-settings.png"));
    light->click();
    QApplication::processEvents();
    CHECK(themes == 2 && corner(fresh) > 200);
    using Update = Panel::Update;
    for (auto stage : {Update::Unknown, Update::Checking, Update::Current, Update::Downloading}) {
        fresh.setState({.update = stage, .version = "1.0.1", .canInstall = true});
        CHECK(!upgrade->isVisible() && version->isVisible() && !version->text().isEmpty());
    }
    fresh.setState({.update = Update::Available, .version = "1.0.2"});
    CHECK(upgrade->isVisible() && upgrade->text() == "Открыть страницу загрузки");
    fresh.setState({.update = Update::Available, .version = "1.0.2", .canInstall = true});
    CHECK(upgrade->text() == "Обновить программу" && version->text() == "Доступна версия 1.0.2.");
    CHECK(fresh.grab().save(folder + "update.png"));
    upgrade->click();
    CHECK(upgrades == 1);
    toRussian->click();
    CHECK(switches == 0);
    toEnglish->click();
    QApplication::processEvents();
    CHECK(switches == 1 && toEnglish->isChecked() && !toRussian->isChecked());
    CHECK(fresh.statusText() == "Add a subscription");
    CHECK(fresh.findChild<QLineEdit *>("subscription")->placeholderText() == "Subscription link");
    fresh.closeManagement();
    CHECK(fits(fresh, fresh.findChild<QAbstractButton *>("primary")));
    CHECK(fresh.grab().save(folder + "english.png"));
    fresh.findChild<QShortcut *>(QString(), Qt::FindDirectChildrenOnly)->activated();
    toRussian->click();
    QApplication::processEvents();
    CHECK(switches == 2 && fresh.statusText() == "Добавьте подписку");

    CHECK(extended.load(QString::fromLocal8Bit(argv[2])) && app.installTranslator(&extended));
    main.resize(main.minimumSize());
    for (auto phase : {Phase::Off, Phase::Online}) {
        main.setState({.phase = phase, .configured = true});
        CHECK(button->text().contains("защищённое") && fits(main, button));
        CHECK(main.grab().save(folder + (phase == Phase::Off ? "long-off.png" : "long-on.png")));
    }
    main.setState({.phase = Phase::Recovering, .configured = true, .waitingForNetwork = true});
    button->click();
    main.setState({.phase = Phase::Off, .configured = true});
    button->click();
    CHECK(toggles == 1 && !button->isEnabled());
    return 0;
}
