#include "include/ui/simple/Panel.h"
#include "include/ui/simple/Setup.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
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
    CHECK(extended.load(QString::fromLocal8Bit(argv[2])) && app.installTranslator(&extended));
    main.resize(360, 590);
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
