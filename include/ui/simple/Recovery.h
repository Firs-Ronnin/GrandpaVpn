#pragma once

namespace Grandpa {
    // Recovery observes the existing supervisor and selector. It can ask for fresh probes,
    // but never starts a profile or owns a second retry loop.
    class Recovery {
    public:
        enum class Issue { None, Offline, Network, Server, Pool, Service, Subscription };
        struct Sample {
            bool coreReady = false;
            bool running = false;
            bool fresh = false;
            bool offline = false;
            bool localOnly = false;
            bool exhausted = false;
            bool usable = false;
            long long lastOkMs = 0;
            long long networkChangedMs = 0;
            unsigned long long build = 0;
        };

        Issue issue() const { return issue_; }
        bool expired() const { return expired_; }

        // The core can restore an old latency sample to rank the first candidates.
        // It must not be enough to confirm a new connection.
        void begin(long long timeMs) {
            *this = {};
            startedMs_ = timeMs;
            firstCheck_ = true;
        }

        void networkChanged(long long timeMs) {
            if (timeMs < startedMs_ || timeMs <= changedMs_) return;
            changedMs_ = timeMs;
            recheck_ = true;
            // Do not charge a sleep or the previous network's outage to this network.
            since_ = -1;
        }

        void subscriptionChanged(unsigned long long build) {
            if (build) replacedBuild_ = build;
        }

        bool takeRecheck() {
            if (!recheck_ || (issue_ != Issue::Network && issue_ != Issue::Server)) return false;
            recheck_ = false;
            return true;
        }

        // Probe times are wall-clock timestamps. Only elapsed time drives the failure budget.
        void observe(const Sample &s, long long elapsedMs) {
            if (s.fresh) networkChanged(s.networkChangedMs);
            const bool confirmed = s.fresh && s.running && !s.exhausted && s.usable &&
                                   s.lastOkMs > 0 && s.lastOkMs >= startedMs_ && s.lastOkMs >= changedMs_;
            const bool replaced = replacedBuild_ && (!s.build || s.build == replacedBuild_);
            if (!s.coreReady) issue_ = Issue::Service;
            else if (s.offline || (s.running && s.localOnly && !confirmed)) issue_ = Issue::Offline;
            else if (replaced) issue_ = Issue::Subscription;
            else if (!s.running || !s.fresh) {
                if (issue_ != Issue::Service && issue_ != Issue::Pool && issue_ != Issue::Subscription)
                    issue_ = Issue::Server;
            } else if (confirmed) {
                issue_ = Issue::None;
                recheck_ = false;
                firstCheck_ = false;
                replacedBuild_ = 0;
            } else if (firstCheck_ && s.usable && s.lastOkMs < startedMs_ && !s.exhausted && !changedMs_) {
                firstCheck_ = false;
                recheck_ = true;
                issue_ = Issue::Server;
            } else if (recheck_) issue_ = Issue::Network;
            else if (s.exhausted) issue_ = Issue::Pool;
            else if (s.usable && changedMs_ && s.lastOkMs < changedMs_) issue_ = Issue::Network;
            else issue_ = Issue::Server;

            // Let the core wait as long as needed for Wi-Fi. All other failures share one
            // budget across service restarts, changing failure reasons and pool rebuilds.
            if (issue_ == Issue::None || issue_ == Issue::Offline) since_ = -1;
            else if (since_ < 0) since_ = elapsedMs;
            expired_ = since_ >= 0 && elapsedMs - since_ >= 120000;
        }

    private:
        Issue issue_ = Issue::None;
        long long startedMs_ = 0;
        bool firstCheck_ = false;
        long long changedMs_ = 0;
        long long since_ = -1;
        unsigned long long replacedBuild_ = 0;
        bool recheck_ = false;
        bool expired_ = false;
    };
}
