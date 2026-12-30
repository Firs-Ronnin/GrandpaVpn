#pragma once

#include <QWidget>
#include "include/ui/simple/Session.h"

class QLabel;
class QLineEdit;

namespace Grandpa {
    class ActionButton;

    // The production controls can be exercised without a running core, database or tray.
    class Panel : public QWidget {
        Q_OBJECT
    public:
        struct State {
            Session::Phase phase = Session::Phase::Off;
            bool configured = false;
            bool importing = false;
            bool granting = false;
            bool waitingForNetwork = false;
            bool guardFailed = false;
            QString message;
        };
        Panel();
        void setState(const State &state);
        QString statusText() const;

    signals:
        void toggleRequested();
        void subscriptionRequested(const QString &url);

    protected:
        void showHint(const QString &message);

    private:
        void click();
        void refresh();
        State state_;
        QLabel *status_, *hint_;
        QLineEdit *link_;
        ActionButton *action_;
        bool debounce_ = false;
    };
}
