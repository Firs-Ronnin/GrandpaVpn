#include "include/ui/simple/Updater.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QUrl>

#include "NkrVersion.h"
#include "include/global/Configs.hpp"
#include "include/global/HTTPRequestHelper.hpp"
#include "include/global/Logger.hpp"
#include "include/global/Utils.hpp"
#include "include/ui/simple/Release.h"
#ifdef Q_OS_WIN
#include "include/sys/windows/InstallSession.h"
#endif

namespace Grandpa {
    static const QString releases = QStringLiteral("https://github.com/Firs-Ronnin/GrandpaVpn/releases");

    bool Updater::installed() {
#ifdef Q_OS_WIN
        static const bool result = Sys::InstallSession::installed();
        return result;
#else
        return false;
#endif
    }

    QString Updater::version() const { return tag_.isEmpty() ? QStringLiteral(NKR_VERSION) : Release::version(tag_); }

    void Updater::set(Stage stage) {
        stage_ = stage;
        emit changed();
    }

    void Updater::check(bool force) {
        if (stage_ != Stage::Unknown && stage_ != Stage::Current && stage_ != Stage::Failed) return;
        if (!force && stage_ == Stage::Current && checked_.isValid() && !checked_.hasExpired(60 * 60 * 1000)) return;
        checked_.start();
        tag_.clear();
        set(Stage::Checking);
        runOnNewThread([self = QPointer<Updater>(this)] {
            HttpGetOptions options;
            // The checksum and the file come from the same place, so TLS vouches for both.
            options.strictTls = true;
            options.maxBytes = 1024 * 1024;
            options.userAgent = QStringLiteral("GrandpaVpn/" NKR_VERSION);
            // The website answers with JSON too. The API allows 60 requests an hour per address,
            // which the users of one VPN server share.
            options.headers = {{"Accept", "application/json"}};
            const auto latest = NetworkRequestHelper::HttpGet(releases + "/latest", options);
            const auto tag = latest.error.isEmpty() ? Release::tag(latest.data) : QString();
            auto stage = tag.isEmpty() ? Stage::Failed : Stage::Current;
            QByteArray checksum;
            if (!tag.isEmpty() && Release::newer(Release::version(tag), QStringLiteral(NKR_VERSION))) {
                options.headers.clear();
                const auto version = Release::version(tag);
                const auto sums = NetworkRequestHelper::HttpGet(
                    QStringLiteral("%1/download/%2/GrandpaVpn-%3-windows-x64-SHA256SUMS.txt").arg(releases, tag, version), options);
                if (sums.error.isEmpty()) checksum = Release::checksum(sums.data, Release::installer(version));
                // The build may still be adding files to a release that is already published.
                stage = !checksum.isEmpty() ? Stage::Available : sums.status == 404 ? Stage::Current : Stage::Failed;
            }
            if (stage == Stage::Failed) LOG_WARN("update check failed: " + latest.error);
            runOnUiThread([self, stage, tag, checksum] {
                if (!self) return;
                if (stage == Stage::Available) {
                    self->tag_ = tag;
                    self->checksum_ = checksum;
                }
                self->set(stage);
            });
        });
    }

    void Updater::proceed() {
        // The file may be gone if the user declined the installation earlier.
        if (stage_ == Stage::Ready && QFile::exists(installer_)) emit ready(installer_);
        else if (stage_ == Stage::Ready || stage_ == Stage::Available || stage_ == Stage::DownloadFailed) {
            if (installed()) download();
            else QDesktopServices::openUrl(QUrl(releases + "/tag/" + tag_));
        } else check(true);
    }

    void Updater::download() {
        // The working directory is the config folder. Its temp folder is emptied on every start.
        const auto folder = QDir::current().absoluteFilePath("temp");
        const auto path = folder + '/' + Release::installer(version());
        const auto name = QDir(Configs::GetBasePath()).relativeFilePath(path);
        const auto url = QStringLiteral("%1/download/%2/%3").arg(releases, tag_, Release::installer(version()));
        set(Stage::Downloading);
        runOnNewThread([self = QPointer<Updater>(this), folder, path, name, url, expected = checksum_] {
            QString error = QDir().mkpath(folder) ? NetworkRequestHelper::DownloadAsset(url, name, false, true)
                                                  : QStringLiteral("cannot create the temp folder");
            if (error.isEmpty()) {
                QFile file(path);
                QCryptographicHash hash(QCryptographicHash::Sha256);
                if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file) || hash.result().toHex() != expected) {
                    file.close();
                    QFile::remove(path);
                    error = QStringLiteral("the installer does not match its checksum");
                }
            }
            if (!error.isEmpty()) LOG_WARN("update download failed: " + error);
            runOnUiThread([self, path, ok = error.isEmpty()] {
                if (!self) return;
                if (ok) self->installer_ = path;
                self->set(ok ? Stage::Ready : Stage::DownloadFailed);
                if (ok) emit self->ready(path);
            });
        });
    }
}
