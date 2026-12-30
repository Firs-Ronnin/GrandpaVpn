#include "include/ui/simple/Panel.h"

#include <QAbstractButton>
#include <QApplication>
#include <QClipboard>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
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
        label("brand")->setText("GrandpaVpn");
        column->addStretch();
        status_ = label("status");
        action_ = new ActionButton(this);
        column->addWidget(action_, 0, Qt::AlignHCenter);
        link_ = new QLineEdit(this);
        link_->setObjectName("subscription");
        link_->setEchoMode(QLineEdit::Password);
        link_->setPlaceholderText(tr("Subscription link"));
        link_->setAccessibleName(tr("Subscription link"));
        link_->setClearButtonEnabled(true);
        column->addWidget(link_);
        hint_ = label("hint");
        hint_->setMinimumHeight(72);
        column->addStretch();
        setMinimumWidth(360);
        resize(414, 590);

        connect(action_, &QAbstractButton::clicked, this, &Panel::click);
        connect(link_, &QLineEdit::textChanged, this, &Panel::refresh);
        connect(link_, &QLineEdit::returnPressed, this, [this] {
            if (!link_->text().isEmpty()) click();
        });
        refresh();
    }

    void Panel::click() {
        if (debounce_ || !action_->isEnabled()) return;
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
        link_->setVisible(setup);
        link_->setEnabled(enabled);
        action_->adding = setup;
        action_->online = phase == Phase::Online;
        action_->setText(action);
        action_->setFont(action_->labelFont());
        action_->setAccessibleName(action);
        action_->setEnabled(enabled && !debounce_);
        action_->update();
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
