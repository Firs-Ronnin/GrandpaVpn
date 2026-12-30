#pragma once

namespace Grandpa {
    // All transitions run on the GUI thread. No callback may start a new user session.
    class Session {
    public:
        using Serial = unsigned long long;
        enum class Phase { Off, Preparing, Starting, Downloading, Online, Recovering, Stopping, Failed };
        struct Observation {
            bool idle = false;
            bool running = false;
            int profile = -1;
            int route = -1;
            bool tun = false;
            bool serverUsable = false;
            bool recovering = false;
        };

        Phase phase() const { return phase_; }
        Serial serial() const { return serial_; }
        int profile() const { return profile_; }
        bool accepted() const { return wantsVpn() && accepted_; }
        bool wantsVpn() const {
            return phase_ == Phase::Preparing || phase_ == Phase::Starting || phase_ == Phase::Downloading ||
                   phase_ == Phase::Online || phase_ == Phase::Recovering;
        }

        bool begin(Serial serial) {
            if (wantsVpn() || phase_ == Phase::Stopping || !serial) return false;
            serial_ = serial;
            profile_ = route_ = -1;
            accepted_ = false;
            triedDownload_ = false;
            phase_ = Phase::Preparing;
            return true;
        }

        bool dispatch(Serial serial, int profile, int route) {
            if (phase_ != Phase::Preparing || serial != serial_ || profile < 0 || route < 0) return false;
            profile_ = profile;
            route_ = route;
            phase_ = Phase::Starting;
            return true;
        }

        bool pendingStart(Serial serial, int profile) const {
            return phase_ == Phase::Starting && serial == serial_ && profile == profile_ && !accepted_;
        }

        bool waitForAssets(Serial serial, int profile) {
            if (!pendingStart(serial, profile) || triedDownload_) return false;
            triedDownload_ = true;
            phase_ = Phase::Downloading;
            return true;
        }

        bool assetsReady(Serial next) {
            if (phase_ != Phase::Downloading || next <= serial_) return false;
            serial_ = next;
            profile_ = route_ = -1;
            phase_ = Phase::Preparing;
            return true;
        }

        bool started(Serial serial, int profile, bool ok) {
            if (!pendingStart(serial, profile)) return false;
            if (ok) accepted_ = true;
            else stop(true);
            return true;
        }

        void stop(bool failed = false) {
            serial_ = 0;
            failed_ = failed;
            phase_ = Phase::Stopping;
        }

        bool unexpectedConnection(const Observation &s) const {
            return wantsVpn() && accepted_ && s.running &&
                   (s.profile != profile_ || s.route != route_ || !s.tun);
        }

        void observe(const Observation &s) {
            if (phase_ == Phase::Stopping) {
                if (s.idle) phase_ = failed_ ? Phase::Failed : Phase::Off;
                return;
            }
            if (!wantsVpn() || !accepted_) return;
            if (s.running && !s.idle && !s.recovering && !unexpectedConnection(s) && s.serverUsable)
                phase_ = Phase::Online;
            else if (phase_ == Phase::Online || s.recovering)
                phase_ = Phase::Recovering;
        }

    private:
        Phase phase_ = Phase::Off;
        Serial serial_ = 0;
        int profile_ = -1;
        int route_ = -1;
        bool accepted_ = false;
        bool triedDownload_ = false;
        bool failed_ = false;
    };
}
