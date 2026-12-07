#pragma once
#include <stdint.h>
#include <time.h>

struct NightClock {
    bool synced = false;
    uint16_t minute = 0;
    bool active = false;
};

const char* night_timezone_name(uint8_t index);
const char* night_timezone_rule(uint8_t index);
NightClock night_clock_now(void);
// Weak real clock provider; native tests replace it with a synthetic epoch.
time_t night_clock_epoch(void);
