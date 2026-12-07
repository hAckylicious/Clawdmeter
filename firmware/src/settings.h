#pragma once
#include "settings_state.h"

// Reads only clawdmeter/ui_cfg{,2}. Never accesses WiFi/account namespaces or
// writes on boot. Mutations return false on save failure and keep old values.
void settings_init(void);
const DeviceSettings& settings_get(void);
bool settings_cycle_timeout(void);
bool settings_toggle_usb_sleep(void);
bool settings_toggle_sound(void);
bool settings_set_animation_mode(AnimationMode mode, uint8_t preview);
bool settings_pin_animation(uint8_t index);
bool settings_toggle_favorite(uint8_t index);
bool settings_toggle_night(void);
bool settings_cycle_night_start(void);
bool settings_cycle_night_end(void);
bool settings_cycle_timezone(void);
