#pragma once

#include <QWidget>
#include <QElapsedTimer>
#include "include/ui/simple/Session.h"
#include "include/ui/simple/Setup.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;

namespace Grandpa {
    class ActionButton;

    // The production controls can be exercised without a running core, database or tray.
    class Panel : public QWidget {
        Q_OBJECT
    public:
        enum class Update { Unknown, Checking, Current, Available, Downloading, Ready, Failed, DownloadFailed };
        struct State {
            Session::Phase phase = Session::Phase::Off;
            bool configured = false;
            bool importing = false;
            bool granting = false;
            bool waitingForNetwork = false;
            bool guardFailed = false;
            QString message;
            SubscriptionInfo subscription;
            QString subscriptionMessage;
            bool refreshing = false;
            bool english = false;
            bool dark = false;
            Update update = Update::Unknown;
            QString version; // The offered one, or the running one when there is no update.
            bool canInstall = false;
            bool autostart = false;
        };
        Panel();
        void setState(const State &state);
        QString statusText() const;
        bool managing() const { return managing_; }
        void closeManagement();

    signals:
        void toggleRequested();
        void subscriptionRequested(const QString &url);
        void managementOpened();
        void managementClosed();
        void refreshRequested();
        void replacementRequested(const QString &url);
        void languageRequested(bool english);
        void themeRequested(bool dark);
        void updateRequested();
        void autostartRequested(bool enabled);

    protected:
        void showHint(const QString &message);
        bool eventFilter(QObject *watched, QEvent *event) override;
        void changeEvent(QEvent *event) override;

    private:
        void click();
        void refresh();
        void buildManagement();
        void openManagement();
        void refreshManagement();
        void back();
        void retranslate();
        void applyTheme();
        void fitHeight();
        State state_;
        QLabel *brand_, *status_, *hint_;
        QLineEdit *link_;
        ActionButton *action_;
        bool debounce_ = false;
        QElapsedTimer taps_;
        int tapCount_ = 0;
        bool managing_ = false;
        bool editing_ = false;
        QScrollArea *scroll_;
        QWidget *management_;
        QLabel *heading_, *details_, *notice_;
        QLineEdit *replacement_;
        QPushButton *update_, *replace_, *back_, *russian_, *english_, *upgrade_, *autostart_, *light_, *dark_;
        QLabel *version_;
        QWidget *languages_, *themes_;
        int page_ = -1;
    };
}
