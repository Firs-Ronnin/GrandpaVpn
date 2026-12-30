#pragma once

#include <QElapsedTimer>
#include <QObject>
#include "include/ui/simple/Panel.h"

namespace Grandpa {
    // Finds a newer GrandpaVpn release and downloads its installer. Never installs by itself.
    class Updater final : public QObject {
        Q_OBJECT
    public:
        using Stage = Panel::Update;
        using QObject::QObject;
        Stage stage() const { return stage_; }
        QString version() const;
        // Only an installed copy can be replaced by the installer. A ZIP copy opens the release page.
        static bool installed();

        // force skips the pause between automatic checks.
        void check(bool force);
        // The button: checks again, opens the release page, or downloads and then emits ready().
        void proceed();

    signals:
        void changed();
        void ready(const QString &installer);

    private:
        void set(Stage stage);
        void download();
        Stage stage_ = Stage::Unknown;
        QString tag_;
        QByteArray checksum_;
        QString installer_;
        QElapsedTimer checked_;
    };
}
