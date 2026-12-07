#include "settings.h"
#include <Preferences.h>

static DeviceSettings current;

void settings_init(void) {
    current = {};
    Preferences prefs;
    if (!prefs.begin("clawdmeter", true)) return;
    current = settings_state::decode(prefs.getUInt("ui_cfg", 0));
    prefs.end();
}

const DeviceSettings& settings_get(void) { return current; }

static bool save(const DeviceSettings& next) {
    Preferences prefs;
    if (!prefs.begin("clawdmeter", false)) return false;
    const bool ok = prefs.putUInt("ui_cfg", settings_state::encode(next)) == sizeof(uint32_t);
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
