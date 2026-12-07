#pragma once
#include "settings_state.h"

namespace night_policy {
inline bool active(const DeviceSettings& s, bool clock_synced, uint16_t minute) {
    if (!s.night_enabled || !clock_synced || minute >= 1440 ||
        s.night_start == s.night_end) return false;
    return s.night_start < s.night_end
        ? minute >= s.night_start && minute < s.night_end
        : minute >= s.night_start || minute < s.night_end;
}

// Manual wake during quiet hours lasts two minutes; USB power cannot renew it.
class ManualWake {
public:
    void reset() { valid_ = false; }
    void activity(uint32_t now, bool scheduled) {
        if (scheduled) { started_ = now; valid_ = true; }
    }
    bool allowed(uint32_t now) const { return valid_ && now - started_ < 120000U; }
private:
    bool valid_ = false;
    uint32_t started_ = 0;
};
}  // namespace night_policy
