#include "include/ui/simple/Controller.h"

#include <QDateTime>
#include <QNetworkInformation>

#include "include/database/DatabaseManager.h"
#include "include/database/entities/Profile.h"
#include "include/engine/EngineHost.h"
#include "include/engine/EngineEvents.h"
#include "include/engine/tests/TestRunner.h"
#include "include/engine/autoselector/AutoSelectorController.h"
#include "include/engine/connection/ConnectionManager.h"
#include "include/engine/services/AssetUpdates.h"
#include "include/engine/supervisor/CoreSupervisor.h"
#include "include/global/RunningProfiles.hpp"
#include "include/stats/autoselector/AutoSelectorMonitor.hpp"
#include "include/sys/CoreElevation.hpp"
#include "include/sys/HostTun.hpp"

namespace Grandpa {
    using Phase = Session::Phase;

    Controller::Controller(Engine::EngineHost *host) : host_(host) {
        const int subscription = setup_.subscription();
        Configs::dataManager->settingsRepo->simpleSubscription = subscription;
        configured_ = subscription >= 0;
        QNetworkInformation::loadDefaultBackend();
        if (auto *network = QNetworkInformation::instance()) {
            connect(network, &QNetworkInformation::reachabilityChanged, this, &Controller::networkChanged);
        }
        deadline_.setSingleShot(true);
        connect(&deadline_, &QTimer::timeout, this, [this] {
            if (phase() == Phase::Downloading)
                stop(tr("Could not download the files needed for this subscription. Try again."));
            else if (session_.wantsVpn())
                stop(tr("No server responded. Check your internet connection and try again."));
        });
        connect(host_->supervisor(), &Engine::CoreSupervisor::coreStarted, this, [this] {
            if (phase() == Phase::Preparing && !granting_) prepare();
        }, Qt::QueuedConnection);
        connect(host_->supervisor(), &Engine::CoreSupervisor::coreGaveUp, this, [this] {
            if (session_.wantsVpn()) stop(tr("The VPN service could not start. Try again."));
        });
        connect(host_->supervisor(), &Engine::CoreSupervisor::stateChanged, this, &Controller::observe, Qt::QueuedConnection);
        connect(host_, &Engine::EngineControl::startFinished, this,
                [this](quint64 serial, int id, Engine::StartOutcome result, const QString &error) {
            using Outcome = Engine::StartOutcome;
            if (closing_ || !session_.pendingStart(serial, id)) return;
            if (result == Outcome::GeoAssetsMissing) {
                downloadAssets(serial, id, error);
                return;
            }
            if (!session_.started(serial, id, result == Outcome::Started)) return;
            if (result != Outcome::Started) {
                if (result == Outcome::TunFailed)
                    stop(tr("Windows could not start the VPN adapter. Close other VPNs and try again."));
                else if (result == Outcome::StrictRouteUnavailable || result == Outcome::KillSwitchInactive)
                    stop(tr("Windows could not enable network protection. Ask for help."));
                else if (result == Outcome::CoreUnavailable)
                    stop(tr("The VPN service could not start. Try again."));
                else
                    stop(tr("Could not start the VPN. Try again."));
                return;
            }
            deadline_.stop();
            recoveryClock_.start();
            observe();
        });
        // A stop or a reconnect may already have superseded the signal by the time it is delivered.
        // Consult the current run rather than treating an old notification as the current status.
        connect(host_, &Engine::EngineControl::connectionStateChanged, this, &Controller::observe, Qt::QueuedConnection);
        connect(host_, &Engine::EngineControl::stopFinished, this, &Controller::observe, Qt::QueuedConnection);
        connect(host_->autoSelector(), &Engine::AutoSelectorController::statusChanged, this, &Controller::observe);
        connect(Engine::EngineEvents::instance(), &Engine::EngineEvents::subscriptionGroupChanged, this,
                [this](int group, const QList<int> &disturbed) {
            if (closing_ || !session_.wantsVpn() || group != subscriptionId_) return;
            if (speedEpoch_) host_->tests()->resetSelectorComparison();
            if (selectedId_ >= 0 && disturbed.contains(selectedId_)) {
                recovery_.subscriptionChanged(selectedBuild_);
                observe();
            }
        });
        connect(&poll_, &QTimer::timeout, this, &Controller::observe);
    }

    void Controller::addSubscription(const QString &url) {
        if (closing_ || configured_ || importing_ || active()) return;
        importing_ = true;
        message_.clear();
        emit changed();
        setup_.addSubscription(url, [this](bool ok) {
            if (closing_) return;
            importing_ = false;
            configured_ = ok;
            if (!ok) message_ = tr("Could not load the subscription. Check the link and your internet connection.");
            emit changed();
        });
    }

    void Controller::toggle() {
        if (closing_ || !configured_ || importing_ || granting_) return;
        if (phase() == Phase::Online || phase() == Phase::Recovering || phase() == Phase::Downloading) {
            stop();
            return;
        }
        if (active() || !session_.begin(host_->nextStartSerial())) return;
        grantAttempted_ = false;
        recovery_.begin(QDateTime::currentMSecsSinceEpoch());
        selectedId_ = subscriptionId_ = -1;
        selectedBuild_ = 0;
        speedEpoch_ = 0;
        message_.clear();
        deadline_.start(60000);
        poll_.start(1000);
        emit changed();
        prepare();
    }

    void Controller::prepare() {
        if (closing_ || phase() != Phase::Preparing || granting_) return;
        auto *core = host_->supervisor();
        if (core->state() == Engine::CoreState::GaveUp) {
            if (core->resetCore()) return;
        }
        if (!core->canStartCore()) {
            stop(tr("The VPN service could not start. Try again."));
            return;
        }
        if (core->state() != Engine::CoreState::Connected || core->awaitingCoreStarted()) return;
        const auto &settings = Configs::dataManager->settingsRepo;
        if (!Sys::HostTun::Conflict(settings->vpn_tun_ipv4_cidr, settings->core_dns_in_port).isEmpty()
            || !host_->tunBlockedReason().isEmpty()) {
            stop(tr("Another VPN or program is using the network adapter. Close it and try again."));
            return;
        }
        if (!host_->tunPrivileged()) {
            if (!grantAttempted_ && Sys::CoreElevation::CanGrant() && !Sys::CoreElevation::GrantIneffective()) {
                requestGrant();
            } else {
                stop(tr("Administrator permission is required. Ask for help starting GrandpaVpn as administrator."));
            }
            return;
        }
        const auto target = setup_.prepare();
        if (target.profile < 0) {
            configured_ = setup_.subscription() >= 0;
            stop(tr("Could not prepare the subscription or the Russian routing rules."));
            return;
        }
        host_->setTun(true, {.save = false, .interactive = false, .restart = false});
        if (!settings->spmode_vpn) {
            stop(tr("Windows could not start the VPN adapter. Close other VPNs and try again."));
            return;
        }
        const auto serial = session_.serial();
        if (!session_.dispatch(serial, target.profile, target.route)) return;
        subscriptionId_ = target.subscription;
        emit changed();
        host_->start({.profileId = target.profile, .interactive = false, .serial = serial});
    }

    void Controller::downloadAssets(Session::Serial serial, int profile, const QString &error) {
        using namespace Engine::AssetUpdates;
        const auto geo = ClassifyGeoError(error);
        if (geo.missingCategory || !geo.isGeo) {
            stop(tr("The routing files do not support this subscription. Ask for help updating them."));
            return;
        }
        if (!session_.waitForAssets(serial, profile)) {
            stop(tr("Could not download the files needed for this subscription. Try again."));
            return;
        }
        needGeoIp_ = geo.refGeoip;
        needGeoSite_ = geo.refGeosite;
        // Xray reports only the first missing file. Fetch both, preserving existing files.
        // A cancelled connection may have left the same download in progress.
        GeoRequest request;
        request.onlyMissing = true;
        UpdateGeoAssets(request, {});
        deadline_.start(180000);
        emit changed();
    }

    void Controller::checkDownload() {
        using namespace Engine::AssetUpdates;
        if (GeoUpdateRunning()) return;
        for (const auto &status : GeoStatus()) {
            const bool required = status.file == GeoFile::GeoIp ? needGeoIp_ : needGeoSite_;
            if (required && (!status.present || status.size <= 0)) {
                stop(tr("Could not download the files needed for this subscription. Try again."));
                return;
            }
        }
        if (!session_.assetsReady(host_->nextStartSerial())) return;
        deadline_.start(60000);
        emit changed();
        prepare();
    }

    void Controller::requestGrant() {
        if (closing_ || granting_ || grantAttempted_ || phase() != Phase::Preparing) return;
        grantAttempted_ = granting_ = true;
        deadline_.stop(); // Time spent answering Windows is not a server timeout.
        emit changed();
        const auto serial = session_.serial();
        Sys::CoreElevation::GrantAsync(this, [this, serial](int code) {
            granting_ = false;
            if (closing_) return;
            if (serial != session_.serial()) {
                emit changed();
                return;
            }
            if (code != Sys::CoreElevation::HelperOk || !host_->supervisor()->resetCore()) {
                stop(tr("Windows permission was not granted. Press Retry to allow the VPN to start."));
                return;
            }
            deadline_.start(60000);
            emit changed();
            // The new core must report its privilege before we touch TUN or dispatch a profile.
        });
    }

    void Controller::compareSpeeds(const Stats::AutoSelectorView &view) {
        if (!view.selectorEpoch || view.groupTag.isEmpty()) return;
        if (speedEpoch_ != view.selectorEpoch) {
            speedEpoch_ = view.selectorEpoch;
            speedClock_.start();
            speedRequested_ = false;
        }
        // Let the first connection and initial latency sweep finish before using bandwidth.
        constexpr int initialDelayMs = 5000;
        constexpr int repeatDelayMs = 10 * 60 * 1000;
        if (speedClock_.elapsed() < (speedRequested_ ? repeatDelayMs : initialDelayMs) ||
            view.membersQualified < 2 || view.balance || view.prioritized() || !view.pinnedTag.isEmpty()) return;
        QHash<QString, int> members;
        for (const auto &member : view.members) {
            if (member.profileID >= 0) members.insert(member.tag, member.profileID);
        }
        if (host_->tests()->runSelectorComparison(view.profileID, view.groupTag, speedEpoch_, members)) {
            speedRequested_ = true;
            speedClock_.restart();
        }
    }

    void Controller::networkChanged() {
        if (closing_ || !session_.accepted()) return;
        recovery_.networkChanged(QDateTime::currentMSecsSinceEpoch());
        if (speedEpoch_) host_->tests()->resetSelectorComparison();
        observe();
    }

    QString Controller::recoveryMessage(bool failed) const {
        using Issue = Recovery::Issue;
        switch (recovery_.issue()) {
        case Issue::Offline:
            return tr("VPN will reconnect when internet access returns.");
        case Issue::Service:
            return failed ? tr("Could not restore the VPN service. Try again.") : tr("Restarting the VPN service…");
        case Issue::Subscription:
            return failed ? tr("No working server was found in the updated subscription. Try again.")
                          : tr("The subscription changed. Selecting another server…");
        case Issue::Pool:
            return failed ? tr("No server in the subscription responded. Try again later.")
                          : tr("Servers are not responding. Checking the subscription for other servers…");
        case Issue::Network:
            if (!failed) return tr("Checking the connection after a network change…");
            break;
        case Issue::Server:
        case Issue::None:
            break;
        }
        return failed ? tr("No server responded. Check your internet connection and try again.") : QString();
    }

    void Controller::updateRecovery(bool live) {
        Recovery::Sample sample;
        sample.coreReady = host_->supervisor()->state() == Engine::CoreState::Connected &&
                           !host_->supervisor()->awaitingCoreStarted();
        sample.running = live;
        if (!sample.coreReady && recovery_.issue() != Recovery::Issue::Service)
            recovery_.networkChanged(QDateTime::currentMSecsSinceEpoch());
        if (auto *network = QNetworkInformation::instance()) {
            using Reach = QNetworkInformation::Reachability;
            const auto reach = network->reachability();
            sample.localOnly = reach == Reach::Disconnected || reach == Reach::Local || reach == Reach::Site;
        }
        const auto now = QDateTime::currentMSecsSinceEpoch();
        const auto views = Stats::autoSelectorMonitor->Snapshots();
        for (const auto &view : views) {
            if (!live || view.forRule || !view.valid || view.profileID != session_.profile() ||
                view.updatedAtMs > now || now - view.updatedAtMs > 10000) continue;
            sample.fresh = true;
            sample.build = view.buildId;
            sample.offline = view.suspended || view.networkOffline;
            sample.networkChangedMs = qMax(view.networkChangedMs, view.suspendedSinceMs);
            sample.exhausted = view.exhaustedSinceMs > 0 ||
                               (view.membersTotal > 0 && view.membersProbed >= view.membersTotal && !view.membersAlive);
            for (const auto &member : view.members) {
                if (!member.selected || member.profileID < 0 || member.profileID != view.selectedProfileID) continue;
                selectedId_ = member.profileID;
                selectedBuild_ = sample.build;
                sample.usable = member.isUsable() && member.lastOKms <= now;
                sample.lastOkMs = member.lastOKms;
                break;
            }
            recovery_.observe(sample, recoveryClock_.elapsed());
            if (recovery_.takeRecheck()) {
                Stats::autoSelectorMonitor->RequestRecheck(view.groupTag, [](const QString &) {});
            }
            if (phase() == Phase::Online && recovery_.issue() == Recovery::Issue::None) compareSpeeds(view);
            return;
        }
        recovery_.observe(sample, recoveryClock_.elapsed());
    }

    void Controller::observe() {
        if (closing_ || !active()) return;
        const auto before = phase();
        const auto state = host_->connectionState();
        const auto running = host_->runningSnapshot();
        const bool live = state == Engine::ConnectionState::Running && running &&
                          host_->supervisor()->state() == Engine::CoreState::Connected;
        Session::Observation snapshot{
            .idle = state == Engine::ConnectionState::Idle && !running && !host_->connection()->stopPending(),
            .running = live, .profile = running ? running->id : -1,
            .route = Configs::RunningRouteId(), .tun = host_->runningTun()};
        // startFinished can precede the engine's transition back to Idle.
        if (before == Phase::Downloading) {
            if (snapshot.idle) checkDownload();
            return;
        }
        if (session_.unexpectedConnection(snapshot)) {
            stop(tr("VPN stopped because the required network settings were not applied."));
            return;
        }
        const auto previousIssue = recovery_.issue();
        if (session_.accepted()) {
            updateRecovery(live);
            if (recovery_.expired()) {
                stop(recoveryMessage(true));
                return;
            }
            snapshot.serverUsable = recovery_.issue() == Recovery::Issue::None;
            snapshot.recovering = !snapshot.serverUsable &&
                (recovery_.issue() != Recovery::Issue::Server || recoveryClock_.elapsed() >= 5000);
        }
        session_.observe(snapshot);
        if (!active()) poll_.stop();
        if (phase() == before && previousIssue == recovery_.issue()) return;
        if (phase() == Phase::Online) message_.clear();
        if (phase() == Phase::Recovering) message_ = recoveryMessage(false);
        emit changed();
    }

    void Controller::stop(const QString &error) {
        deadline_.stop();
        message_ = error;
        session_.stop(!error.isEmpty());
        emit changed();
        host_->stop({.manual = true, .interactive = false});
        observe(); // Cancellation during ranking can leave the engine idle without emitting stopFinished.
    }

    void Controller::shutdown() {
        closing_ = true;
        deadline_.stop();
        poll_.stop();
        if (session_.wantsVpn()) host_->stop({.manual = true, .interactive = false});
    }
}
