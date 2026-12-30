#include "include/ui/simple/Panel.h"

#include <QAbstractButton>
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QShortcut>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace Grandpa {
    class ActionButton final : public QAbstractButton {
    public:
        explicit ActionButton(QWidget *parent) : QAbstractButton(parent) {
            setObjectName("primary");
            setFocusPolicy(Qt::StrongFocus);
            setCursor(Qt::PointingHandCursor);
            setFixedSize(252, 252);
        }
        static QRect labelRect() { return {34, 132, 184, 70}; }
        QFont labelFont() const {
            auto result = font();
            result.setWeight(QFont::DemiBold);
            for (int pixels = 21; pixels >= 16; --pixels) {
                result.setPixelSize(pixels);
                const auto bounds = QFontMetrics(result).boundingRect(labelRect(), Qt::AlignCenter | Qt::TextWordWrap, text());
                if (bounds.width() <= labelRect().width() && bounds.height() <= labelRect().height()) break;
            }
            return result;
        }
        bool online = false;
        bool adding = false;

    private:
        bool hitButton(const QPoint &position) const override {
            const auto delta = position - rect().center();
            return QPoint::dotProduct(delta, delta) <= 112 * 112;
        }

        void paintEvent(QPaintEvent *) override {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing);
            const QColor tone = !isEnabled() ? QColor("#52677C") :
                                online ? QColor("#007563") : QColor("#1851BA");
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(tone.red(), tone.green(), tone.blue(), 22));
            p.drawEllipse(rect().adjusted(3, 3, -3, -3));
            if (hasFocus()) {
                p.setPen(QPen(tone, 2, Qt::DashLine));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(rect().adjusted(5, 5, -5, -5));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(isDown() ? tone.darker(125) : tone);
            p.drawEllipse(rect().adjusted(14, 14, -14, -14));
            p.setPen(QPen(Qt::white, 7, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            if (adding) {
                p.drawLine(99, 94, 153, 94);
                p.drawLine(126, 67, 126, 121);
            } else {
                p.drawArc(QRect(94, 65, 64, 64), 132 * 16, 276 * 16);
                p.drawLine(126, 56, 126, 93);
            }
            p.setFont(font());
            p.drawText(labelRect(), Qt::AlignCenter | Qt::TextWordWrap, text());
        }
    };

    Panel::Panel() {
        setWindowTitle("GrandpaVpn");
        setObjectName("GrandpaWindow");
        setStyleSheet(R"(
            #GrandpaWindow { background: #F7F9FD; }
            QLabel { color: #152B44; font: 18px "Segoe UI"; }
            QLabel#brand { font: 600 18px "Segoe UI"; color: #1851BA; }
            QLabel#status { font: 600 28px "Segoe UI"; }
            QLabel#hint { color: #3F546D; }
            QLineEdit { background: white; color: #152B44; border: 2px solid #9BAFC8;
                        padding: 10px; border-radius: 9px; font: 18px "Segoe UI"; }
            QLineEdit:focus { border-color: #1851BA; }
            QScrollArea { background: transparent; }
            #management QPushButton { font: 600 17px "Segoe UI"; min-height: 46px; border-radius: 10px;
                                      border: 2px solid #CFDDF5; background: white; color: #1851BA; }
            #management QPushButton[primary="true"] {
                background: #1851BA; color: white; border-color: #1851BA;
            }
            #management QPushButton:checked { background: #DBE8FF; border-color: #1851BA; }
            #management QPushButton#goBack { background: transparent; border-color: transparent; }
            #management QPushButton:focus { border-color: #E69B15; }
            #management QPushButton:pressed { background: #DBE8FF; color: #163765; }
            #management QPushButton:disabled { background: #E9EEF6; color: #596980; border-color: #E9EEF6; }
            QLabel#subscriptionDetails { background: white; border-radius: 12px; padding: 14px; }
            QLabel#subscriptionNotice, QLabel#version { color: #3F546D; font-size: 16px; }
            QLabel#subscriptionHeading { font: 600 24px "Segoe UI"; }
        )");
        auto *column = new QVBoxLayout(this);
        column->setContentsMargins(26, 22, 26, 24);
        column->setSpacing(12);
        const auto label = [this, column](const QString &name) {
            auto *item = new QLabel(this);
            item->setObjectName(name);
            item->setAlignment(Qt::AlignCenter);
            item->setTextFormat(Qt::PlainText);
            item->setWordWrap(true);
            column->addWidget(item);
            return item;
        };
        brand_ = label("brand");
        brand_->setText("GrandpaVpn");
        brand_->installEventFilter(this);
        auto *shortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), this);
        shortcut->setAutoRepeat(false);
        connect(shortcut, &QShortcut::activated, this, &Panel::openManagement);
        column->addStretch();
        status_ = label("status");
        action_ = new ActionButton(this);
        column->addWidget(action_, 0, Qt::AlignHCenter);
        link_ = new QLineEdit(this);
        link_->setObjectName("subscription");
        link_->setEchoMode(QLineEdit::Password);
        link_->setClearButtonEnabled(true);
        column->addWidget(link_);
        hint_ = label("hint");
        hint_->setMinimumHeight(72);
        buildManagement();
        // Scrolls when the settings do not fit on a small screen.
        scroll_ = new QScrollArea(this);
        scroll_->setFrameShape(QFrame::NoFrame);
        scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll_->setFocusPolicy(Qt::NoFocus);
        scroll_->setWidgetResizable(true);
        scroll_->setWidget(management_);
        scroll_->viewport()->setAutoFillBackground(false);
        management_->setAutoFillBackground(false);
        management_->show();
        column->addWidget(scroll_);
        column->addStretch();
        // The minimum height is computed for this width. A narrower window would wrap more lines.
        setMinimumWidth(414);
        resize(414, height());
        retranslate();

        connect(action_, &QAbstractButton::clicked, this, &Panel::click);
        connect(link_, &QLineEdit::textChanged, this, &Panel::refresh);
        connect(link_, &QLineEdit::returnPressed, this, [this] {
            if (!link_->text().isEmpty()) click();
        });
        refresh();
    }

    bool Panel::eventFilter(QObject *watched, QEvent *event) {
        // Windows delivers two releases for a double click. Count releases only.
        if (watched == brand_ && event->type() == QEvent::MouseButtonRelease && !managing_) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::LeftButton && brand_->rect().contains(mouse->position().toPoint())) {
                if (!taps_.isValid() || taps_.elapsed() > 1500) {
                    tapCount_ = 0;
                    taps_.start();
                }
                if (++tapCount_ == 3) {
                    tapCount_ = 0;
                    openManagement();
                }
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    void Panel::buildManagement() {
        management_ = new QWidget(this);
        management_->setObjectName("management");
        auto *box = new QVBoxLayout(management_);
        box->setContentsMargins(0, 0, 0, 0);
        box->setSpacing(12);
        const auto label = [this, box](const QString &name) {
            auto *item = new QLabel(management_);
            item->setObjectName(name);
            item->setTextFormat(Qt::PlainText);
            item->setAlignment(Qt::AlignCenter);
            item->setWordWrap(true);
            box->addWidget(item);
            return item;
        };
        heading_ = label("subscriptionHeading");
        details_ = label("subscriptionDetails");
        replacement_ = new QLineEdit(management_);
        replacement_->setObjectName("replacementLink");
        replacement_->setEchoMode(QLineEdit::Password);
        replacement_->setClearButtonEnabled(true);
        box->addWidget(replacement_);
        notice_ = label("subscriptionNotice");
        const auto button = [this, box](const QString &name) {
            auto *item = new QPushButton(management_);
            item->setObjectName(name);
            item->setCursor(Qt::PointingHandCursor);
            box->addWidget(item);
            return item;
        };
        update_ = button("updateSubscription");
        replace_ = button("replaceSubscription");
        autostart_ = button("autostart");
        connect(autostart_, &QPushButton::clicked, this, [this] { emit autostartRequested(!state_.autostart); });
        languages_ = new QWidget(management_);
        auto *row = new QHBoxLayout(languages_);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(12);
        const auto language = [this, row](const QString &name, const QString &text, bool english) {
            auto *item = new QPushButton(text, languages_);
            item->setObjectName(name);
            item->setCursor(Qt::PointingHandCursor);
            item->setCheckable(true);
            item->setAutoExclusive(true);
            row->addWidget(item, 1);
            connect(item, &QPushButton::clicked, this, [this, english] {
                if (state_.english != english) emit languageRequested(english);
            });
            return item;
        };
        // Each language is named in itself, so it can be found from the other one.
        russian_ = language("languageRussian", QStringLiteral("Русский"), false);
        english_ = language("languageEnglish", QStringLiteral("English"), true);
        box->addWidget(languages_);
        version_ = label("version");
        upgrade_ = button("updateApp");
        connect(upgrade_, &QPushButton::clicked, this, &Panel::updateRequested);
        back_ = button("goBack");
        connect(update_, &QPushButton::clicked, this, [this] {
            if (!editing_) {
                emit refreshRequested();
                return;
            }
            replacement_->selectAll();
            replacement_->paste();
            replacement_->setFocus();
        });
        connect(back_, &QPushButton::clicked, this, &Panel::back);
        connect(new QShortcut(QKeySequence(Qt::Key_Escape), management_), &QShortcut::activated, this, &Panel::back);
        connect(replacement_, &QLineEdit::textChanged, this, &Panel::refreshManagement);
        connect(replace_, &QPushButton::clicked, this, [this] {
            if (!editing_) {
                editing_ = true;
                refreshManagement();
                replacement_->setFocus();
            } else {
                const auto url = replacement_->text();
                editing_ = false;
                replacement_->clear();
                emit replacementRequested(url);
            }
        });
    }

    void Panel::openManagement() {
        using Phase = Session::Phase;
        if (managing_ || state_.importing || state_.granting ||
            (state_.phase != Phase::Off && state_.phase != Phase::Failed &&
             state_.phase != Phase::Online && state_.phase != Phase::Recovering)) return;
        managing_ = true;
        tapCount_ = 0;
        emit managementOpened();
        refresh();
        back_->setFocus();
    }

    void Panel::closeManagement() {
        if (!managing_) return;
        managing_ = editing_ = false;
        replacement_->clear();
        emit managementClosed();
        refresh();
        action_->setFocus();
    }

    void Panel::back() {
        if (!editing_) return closeManagement();
        editing_ = false;
        replacement_->clear();
        refreshManagement();
        back_->setFocus();
    }

    void Panel::refreshManagement() {
        if (!managing_) return;
        const auto &info = state_.subscription;
        const bool offline = state_.phase == Session::Phase::Off || state_.phase == Session::Phase::Failed;
        const bool busy = state_.importing || state_.refreshing;
        heading_->setText(editing_ ? tr("New subscription") : tr("Settings"));
        QStringList lines;
        lines << details_->fontMetrics().elidedText(info.host, Qt::ElideMiddle, qMax(240, width() - 88));
        if (!editing_) {
            const auto date = [](qint64 seconds, const QString &format) {
                return QDateTime::fromSecsSinceEpoch(seconds).toString(format);
            };
            lines << tr("Servers in subscription: %1").arg(info.servers);
            if (info.updated > 0) lines << tr("Updated %1").arg(date(info.updated, "dd.MM.yyyy HH:mm"));
            if (info.expires > 0) lines << tr("Valid until %1").arg(date(info.expires, "dd.MM.yyyy"));
            if (info.remaining >= 0)
                lines << tr("Traffic left: %1").arg(QLocale().formattedDataSize(info.remaining, 1, QLocale::DataSizeSIFormat));
        }
        details_->setText(lines.join('\n'));
        // Before the first subscription there is only the language to choose.
        details_->setVisible(state_.configured);
        update_->setVisible(state_.configured);
        replace_->setVisible(state_.configured);
        autostart_->setVisible(state_.configured && !editing_);
        autostart_->setText(state_.autostart ? tr("Turn VPN on with Windows: yes") : tr("Turn VPN on with Windows: no"));
        languages_->setVisible(!editing_);
        QString version, upgrade;
        switch (state_.update) {
        case Update::Unknown:
        case Update::Checking:
            version = tr("Checking for updates…");
            break;
        case Update::Current:
            version = tr("Version %1. No updates.").arg(state_.version);
            break;
        case Update::Available:
        case Update::Ready:
            version = tr("Version %1 is available.").arg(state_.version);
            upgrade = state_.canInstall ? tr("Update GrandpaVpn") : tr("Open download page");
            break;
        case Update::Downloading:
            version = tr("Downloading version %1…").arg(state_.version);
            break;
        case Update::Failed:
            version = tr("Could not check for updates.");
            upgrade = tr("Check again");
            break;
        case Update::DownloadFailed:
            version = tr("Could not download the update.");
            upgrade = tr("Download again");
            break;
        }
        version_->setText(version);
        version_->setVisible(!editing_);
        upgrade_->setText(upgrade);
        upgrade_->setVisible(!editing_ && !upgrade.isEmpty());
        (state_.english ? english_ : russian_)->setChecked(true);
        QString notice = state_.subscriptionMessage;
        if (editing_) notice = tr("We will switch only if a new server responds.");
        else if (!offline && !busy) {
            if (!notice.isEmpty()) notice += '\n';
            notice += tr("Turn VPN off to change the subscription.");
        }
        notice_->setText(notice);
        notice_->setVisible(!notice.isEmpty());
        replacement_->setVisible(editing_);
        update_->setEnabled(!busy);
        update_->setText(editing_ ? tr("Paste link") : tr("Update subscription"));
        replace_->setEnabled(offline && !busy && (!editing_ || !replacement_->text().trimmed().isEmpty()));
        replace_->setText(editing_ ? tr("Check and switch") : tr("Change subscription"));
        const auto primary = [](QPushButton *button, bool enabled) {
            if (button->property("primary").toBool() == enabled) return;
            button->setProperty("primary", enabled);
            button->style()->unpolish(button);
            button->style()->polish(button);
        };
        primary(update_, !editing_);
        primary(replace_, editing_);
        back_->setText(editing_ || state_.importing ? tr("Cancel") : tr("Back"));
        fitHeight();
    }

    void Panel::retranslate() {
        link_->setPlaceholderText(tr("Subscription link"));
        link_->setAccessibleName(tr("Subscription link"));
        replacement_->setPlaceholderText(tr("New subscription link"));
        replacement_->setAccessibleName(tr("New subscription link"));
        for (auto *item : {russian_, english_}) item->setAccessibleDescription(tr("Interface language"));
    }

    void Panel::changeEvent(QEvent *event) {
        QWidget::changeEvent(event);
        if (event->type() != QEvent::LanguageChange) return;
        retranslate();
        refresh();
    }

    // Keeps the window as tall as its content needs. It grows for longer text, and shrinks
    // only when another page opens, so the button does not jump while connecting.
    void Panel::fitHeight() {
        const int page = managing_ ? (editing_ ? 3 : 2) : (state_.configured ? 1 : 0);
        for (auto *child : findChildren<QWidget *>()) child->ensurePolished();
        management_->layout()->invalidate();
        const auto area = screen()->availableGeometry();
        const int frame = qMax(40, frameGeometry().height() - height());
        const int limit = area.height() - frame;
        if (managing_) {
            // A scroll area does not ask for the height of its content. Give it what is left.
            scroll_->setFixedHeight(1);
            layout()->invalidate();
            const auto margins = layout()->contentsMargins();
            const int content = management_->layout()->totalHeightForWidth(width() - margins.left() - margins.right());
            scroll_->setFixedHeight(qBound(1, limit - layout()->totalHeightForWidth(width()) + 1, content));
        }
        layout()->invalidate();
        const int needed = qMin(layout()->totalHeightForWidth(width()), limit);
        const int before = height();
        setMinimumHeight(needed);
        if (page != page_ && !isMaximized() && !isFullScreen()) resize(width(), needed);
        page_ = page;
        // Growing near the bottom of the screen must not push the buttons out of sight.
        const int hidden = frameGeometry().bottom() - area.bottom();
        if (isVisible() && !isMinimized() && !isMaximized() && height() > before && hidden > 0)
            move(x(), qMax(area.top(), y() - hidden));
    }

    void Panel::click() {
        if (managing_ || debounce_ || !action_->isEnabled()) return;
        debounce_ = true;
        QTimer::singleShot(650, this, [this] { debounce_ = false; refresh(); });
        if (state_.configured) {
            emit toggleRequested();
        } else {
            // Access the clipboard only in response to an explicit Paste action.
            const auto url = link_->text().isEmpty() ? QApplication::clipboard()->text() : link_->text();
            link_->clear();
            emit subscriptionRequested(url);
        }
        refresh();
    }

    void Panel::refresh() {
        using Phase = Session::Phase;
        QString status, action, hint;
        const auto phase = state_.phase;
        const bool setup = !state_.configured;
        bool enabled = phase != Phase::Stopping;
        if (setup) {
            status = tr("Add a subscription");
            action = link_->text().isEmpty() ? tr("Paste link") : tr("Add link");
            hint = tr("Copy the link you received and press Paste link, or type it in the field.");
            if (state_.importing) {
                status = tr("Checking the link…");
                enabled = false;
            }
        } else if (phase == Phase::Off || phase == Phase::Failed) {
            status = tr("VPN is off");
            action = phase == Phase::Off ? tr("Turn VPN on") : tr("Retry");
            hint = tr("The server will be selected automatically.");
        } else if (phase == Phase::Downloading) {
            status = tr("Downloading files…");
            action = tr("Cancel");
            hint = tr("VPN will connect automatically when the download finishes.");
        } else if (phase == Phase::Online || phase == Phase::Recovering) {
            status = phase == Phase::Online ? tr("VPN is on") :
                     state_.waitingForNetwork ? tr("Waiting for internet…") : tr("Reconnecting…");
            action = tr("Turn VPN off");
            hint = phase == Phase::Online ? tr("Russian sites on the bypass list open directly.")
                                         : tr("Checking other servers. You can turn VPN off.");
        } else {
            enabled = false;
            status = phase == Phase::Stopping ? tr("Turning VPN off…") :
                     phase == Phase::Starting ? tr("Selecting a server…") : tr("Connecting…");
            if (state_.granting) hint = tr("Allow Windows to start the VPN service.");
        }
        if (!enabled) action = tr("Please wait…");
        if (!state_.message.isEmpty()) hint = state_.message;
        if (state_.guardFailed) hint = tr("The network protection service needs attention. Ask for help.");
        status_->setText(status);
        showHint(hint);
        scroll_->setVisible(managing_);
        status_->setVisible(!managing_);
        action_->setVisible(!managing_);
        hint_->setVisible(!managing_);
        link_->setVisible(setup && !managing_);
        refreshManagement();
        link_->setEnabled(enabled);
        action_->adding = setup;
        action_->online = phase == Phase::Online;
        action_->setText(action);
        action_->setFont(action_->labelFont());
        action_->setAccessibleName(action);
        action_->setEnabled(enabled && !debounce_);
        action_->update();
        fitHeight();
    }

    void Panel::setState(const State &state) {
        state_ = state;
        refresh();
    }

    QString Panel::statusText() const { return status_->text(); }

    void Panel::showHint(const QString &message) {
        hint_->setText(message);
        action_->setAccessibleDescription(statusText() + ". " + message);
    }
}
