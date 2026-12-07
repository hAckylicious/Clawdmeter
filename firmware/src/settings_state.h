#pragma once
#include <stdint.h>

// Non-secret, device-local UI preferences. One versioned NVS value avoids
// partially saving related settings; unknown/corrupt formats use safe defaults.
struct DeviceSettings {
    bool sound = false;       // reset chime is explicitly opt-in
    bool sleep_on_usb = false;
    uint8_t timeout_index = 3;  // 30 minutes, matching the original firmware
};

namespace settings_state {
static constexpr uint8_t TIMEOUT_MINUTES[] = {0, 5, 15, 30, 60};
static constexpr uint8_t TIMEOUT_COUNT = sizeof(TIMEOUT_MINUTES);
static constexpr uint32_t FORMAT = 0xC1010000;
static constexpr uint32_t VALUE_MASK = 0x00000703;

inline uint32_t encode(const DeviceSettings& s) {
    return FORMAT | (uint32_t(s.timeout_index) << 8) |
           (s.sleep_on_usb ? 2U : 0U) | (s.sound ? 1U : 0U);
}

inline DeviceSettings decode(uint32_t value) {
    if ((value & ~VALUE_MASK) != FORMAT || ((value >> 8) & 7) >= TIMEOUT_COUNT) {
        return {};
    }
    return {bool(value & 1), bool(value & 2), uint8_t((value >> 8) & 7)};
}

inline uint32_t timeout_ms(const DeviceSettings& s) {
    return uint32_t(TIMEOUT_MINUTES[s.timeout_index]) * 60U * 1000U;
}

inline bool should_sleep(const DeviceSettings& s, uint32_t now,
                         uint32_t last_activity, bool usb_present) {
    const uint32_t timeout = timeout_ms(s);
    return timeout != 0 && (!usb_present || s.sleep_on_usb) &&
           now - last_activity >= timeout;
}
}  // namespace settings_state
