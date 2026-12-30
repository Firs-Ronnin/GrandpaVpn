#pragma once

namespace Engine {
    // Only the simple front end can open a session. The core resumes it with serial zero.
    class SimpleStartIntent {
    public:
        bool accept(int profile, unsigned long long serial, bool fromClient) {
            if (fromClient && serial && profile >= 0) {
                if (serial <= serial_) return false;
                profile_ = profile;
                serial_ = serial;
            }
            return profile_ >= 0 && profile == profile_ && (!serial || serial == serial_);
        }

        void clear() {
            profile_ = -1;
            // nextStartSerial() is monotonic. Keep the last serial so a delayed
            // client request cannot reopen the session after a manual stop.
        }

    private:
        int profile_ = -1;
        unsigned long long serial_ = 0;
    };
}
