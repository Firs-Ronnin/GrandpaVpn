#pragma once

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QVersionNumber>

// Reads what GitHub publishes with a release. No network here, so the rules can be tested offline.
namespace Grandpa::Release {
    // The tag, "1.2.3" or "v1.2.3". Empty for anything else: it becomes a part of URLs and file names.
    inline QString tag(const QByteArray &json) {
        static const QRegularExpression pattern(QStringLiteral("\\Av?[0-9]{1,5}\\.[0-9]{1,5}\\.[0-9]{1,5}\\z"));
        const auto name = QJsonDocument::fromJson(json).object().value("tag_name").toString();
        return pattern.match(name).hasMatch() ? name : QString();
    }

    inline QString version(const QString &tag) { return tag.startsWith('v') ? tag.mid(1) : tag; }

    // A development build "1.2.3-dev.<hash>" is made after 1.2.3, so only 1.2.4 is newer.
    inline bool newer(const QString &offered, const QString &current) {
        const auto running = QVersionNumber::fromString(current);
        return !running.isNull() && QVersionNumber::fromString(offered) > running;
    }

    inline QString installer(const QString &version) {
        return QStringLiteral("GrandpaVpn-%1-windows-x64-setup.exe").arg(version);
    }

    // The SHA-256 of a file listed by sha256sum, in lower case. Empty when it is not listed.
    inline QByteArray checksum(const QByteArray &sums, const QString &file) {
        static const QRegularExpression pattern(QStringLiteral("\\A([0-9a-fA-F]{64}) [ *](.+)\\z"));
        for (const auto &line : sums.split('\n')) {
            const auto match = pattern.match(QString::fromUtf8(line.trimmed()));
            if (match.hasMatch() && match.captured(2) == file) return match.captured(1).toLatin1().toLower();
        }
        return {};
    }
}
