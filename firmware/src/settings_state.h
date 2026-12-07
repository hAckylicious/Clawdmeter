#pragma once
#include <stdint.h>

// Non-secret, device-local UI preferences. One versioned NVS value avoids
// partially saving related settings; unknown/corrupt formats use safe defaults.
enum class AnimationMode : uint8_t { Automatic, Pinned, Favorites };

struct DeviceSettings {
    bool sound = false;       // reset chime is explicitly opt-in
    bool sleep_on_usb = false;
    uint8_t timeout_index = 3;  // 30 minutes, matching the original firmware
    AnimationMode animation_mode = AnimationMode::Automatic;
    uint8_t animation = 0;
    uint16_t favorites = 1;
    bool night_enabled = false;
    uint16_t night_start = 23 * 60;
    uint16_t night_end = 7 * 60;
    uint8_t timezone = 0;  // Berlin (automatic DST); also UTC/London/New York
};

namespace settings_state {
static constexpr uint8_t TIMEOUT_MINUTES[] = {0, 5, 15, 30, 60};
static constexpr uint8_t TIMEOUT_COUNT = sizeof(TIMEOUT_MINUTES);
static constexpr uint32_t FORMAT = 0xC1010000;
static constexpr uint32_t VALUE_MASK = 0x00000703;
static constexpr uint8_t ANIMATION_COUNT = 13;
static constexpr uint16_t FAVORITES_MASK = (1U << ANIMATION_COUNT) - 1;
static constexpr uint8_t TIMEZONE_COUNT = 4;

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

// V2 is a single 64-bit value in a NEW key, retaining V1 for safe downgrade.
// Bits: base 0..4, playback 5..6, animation 7..10, favorites 11..23,
// night enabled 24, start 25..35, end 36..46, timezone 47..48.
static constexpr uint64_t FORMAT_V2 = UINT64_C(0xC102000000000000);
static constexpr uint64_t MASK_V2 = (UINT64_C(1) << 49) - 1;

inline uint64_t encode_v2(const DeviceSettings& s) {
    return FORMAT_V2 | uint64_t(s.sound) | (uint64_t(s.sleep_on_usb) << 1) |
        (uint64_t(s.timeout_index) << 2) | (uint64_t(s.animation_mode) << 5) |
        (uint64_t(s.animation) << 7) | (uint64_t(s.favorites) << 11) |
        (uint64_t(s.night_enabled) << 24) | (uint64_t(s.night_start) << 25) |
        (uint64_t(s.night_end) << 36) | (uint64_t(s.timezone) << 47);
}

inline bool decode_v2(uint64_t value, DeviceSettings& out) {
    if ((value & ~MASK_V2) != FORMAT_V2) return false;
    DeviceSettings s;
    s.sound = value & 1;
    s.sleep_on_usb = value & 2;
    s.timeout_index = (value >> 2) & 7;
    s.animation_mode = AnimationMode((value >> 5) & 3);
    s.animation = (value >> 7) & 15;
    s.favorites = (value >> 11) & FAVORITES_MASK;
    s.night_enabled = (value >> 24) & 1;
    s.night_start = (value >> 25) & 2047;
    s.night_end = (value >> 36) & 2047;
    s.timezone = (value >> 47) & 3;
    if (s.timeout_index >= TIMEOUT_COUNT || uint8_t(s.animation_mode) > 2 ||
        s.animation >= ANIMATION_COUNT || s.night_start >= 1440 ||
        s.night_end >= 1440 || s.night_start == s.night_end ||
        (s.animation_mode == AnimationMode::Favorites && !s.favorites)) return false;
    out = s;
    return true;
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
