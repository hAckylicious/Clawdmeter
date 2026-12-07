#include "settings.h"
#include <Preferences.h>

static DeviceSettings current;

void settings_init(void) {
    current = {};
    Preferences prefs;
    if (!prefs.begin("clawdmeter", true)) return;
    current = settings_state::decode(prefs.getUInt("ui_cfg", 0));
    // Missing/corrupt V2 retains V1 values, with new features safely off/auto.
    settings_state::decode_v2(prefs.getULong64("ui_cfg2", 0), current);
    prefs.end();
}

const DeviceSettings& settings_get(void) { return current; }

static bool save(const DeviceSettings& next) {
    Preferences prefs;
    if (!prefs.begin("clawdmeter", false)) return false;
    const bool ok = prefs.putULong64("ui_cfg2", settings_state::encode_v2(next)) == sizeof(uint64_t);
    prefs.end();
    if (ok) current = next;
    return ok;
}

bool settings_cycle_timeout(void) {
    DeviceSettings next = current;
    next.timeout_index = (next.timeout_index + 1) % settings_state::TIMEOUT_COUNT;
    return save(next);
}

bool settings_toggle_usb_sleep(void) {
    DeviceSettings next = current;
    next.sleep_on_usb = !next.sleep_on_usb;
    return save(next);
}

bool settings_toggle_sound(void) {
    DeviceSettings next = current;
    next.sound = !next.sound;
    return save(next);
}

bool settings_set_animation_mode(AnimationMode mode, uint8_t preview) {
    if (uint8_t(mode) > 2 || preview >= settings_state::ANIMATION_COUNT ||
        (mode == AnimationMode::Favorites && !current.favorites)) return false;
    DeviceSettings next = current;
    next.animation_mode = mode;
    if (mode == AnimationMode::Pinned) next.animation = preview;
    return save(next);
}

bool settings_pin_animation(uint8_t index) {
    return settings_set_animation_mode(AnimationMode::Pinned, index);
}

bool settings_toggle_favorite(uint8_t index) {
    if (index >= settings_state::ANIMATION_COUNT) return false;
    DeviceSettings next = current;
    next.favorites ^= uint16_t(1U << index);
    if (!next.favorites && next.animation_mode == AnimationMode::Favorites) return false;
    return save(next);
}

bool settings_toggle_night(void) {
    DeviceSettings next = current;
    next.night_enabled = !next.night_enabled;
    return save(next);
}

bool settings_cycle_night_start(void) {
    DeviceSettings next = current;
    next.night_start = (next.night_start + 30) % 1440;
    if (next.night_start == next.night_end) next.night_start = (next.night_start + 30) % 1440;
    return save(next);
}

bool settings_cycle_night_end(void) {
    DeviceSettings next = current;
    next.night_end = (next.night_end + 30) % 1440;
    if (next.night_end == next.night_start) next.night_end = (next.night_end + 30) % 1440;
    return save(next);
}

bool settings_cycle_timezone(void) {
    DeviceSettings next = current;
    next.timezone = (next.timezone + 1) % settings_state::TIMEZONE_COUNT;
    return save(next);
}
