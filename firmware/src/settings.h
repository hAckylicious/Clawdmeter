#pragma once
#include "settings_state.h"

// Reads only clawdmeter/ui_cfg. Never accesses WiFi/account namespaces or
// writes on boot. Mutations return false on save failure and keep old values.
void settings_init(void);
const DeviceSettings& settings_get(void);
bool settings_cycle_timeout(void);
bool settings_toggle_usb_sleep(void);
bool settings_toggle_sound(void);
