#include "brightness.h"
#include "idle.h"
#include <Preferences.h>
#include <Arduino.h>

// Four-step ramp. The default (index 2) is 200 — identical to the prior
// hard-coded DISPLAY_DEFAULT_BRIGHTNESS, so cycling is purely additive.
static const uint8_t LEVELS[] = {64, 128, 200, 255};
#define LEVELS_COUNT (sizeof(LEVELS) / sizeof(LEVELS[0]))
#define DEFAULT_IDX  2

static uint8_t cur_idx = DEFAULT_IDX;

void brightness_init(void) {
    Preferences prefs;
    cur_idx = DEFAULT_IDX;
    if (prefs.begin("clawdmeter", true)) {
        uint8_t saved_idx = prefs.getUChar("brt_idx", 0xFF);
        prefs.end();
        if (saved_idx < LEVELS_COUNT) cur_idx = saved_idx;
    }
    idle_set_awake_brightness(LEVELS[cur_idx]);
    Serial.printf("Brightness init: level=%u (idx=%u)\n", LEVELS[cur_idx], cur_idx);
}

bool brightness_cycle(void) {
    const uint8_t next = (cur_idx + 1) % LEVELS_COUNT;
    Preferences prefs;
    if (!prefs.begin("clawdmeter", false)) return false;
    const bool saved = prefs.putUChar("brt_idx", next) == 1;
    prefs.end();
    if (!saved) return false;
    cur_idx = next;

    idle_set_awake_brightness(LEVELS[cur_idx]);
    Serial.printf("Brightness cycled: level=%u (idx=%u)\n", LEVELS[cur_idx], cur_idx);
    return true;
}

uint8_t brightness_get(void) {
    return LEVELS[cur_idx];
}

uint8_t brightness_step(void) { return cur_idx + 1; }
uint8_t brightness_step_count(void) { return LEVELS_COUNT; }
