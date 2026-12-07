#include "night_clock.h"
#include "night_policy.h"
#include "settings.h"
#include <stdlib.h>

const char* night_timezone_name(uint8_t index) {
    static const char* names[] = {"Berlin", "UTC", "London", "New York"};
    return names[index < settings_state::TIMEZONE_COUNT ? index : 0];
}

const char* night_timezone_rule(uint8_t index) {
    static const char* rules[] = {
        "CET-1CEST,M3.5.0/2,M10.5.0/3", "UTC0",
        "GMT0BST,M3.5.0/1,M10.5.0/2", "EST5EDT,M3.2.0/2,M11.1.0/2"
    };
    return rules[index < settings_state::TIMEZONE_COUNT ? index : 0];
}

time_t __attribute__((weak)) night_clock_epoch(void) { return time(nullptr); }

NightClock night_clock_now(void) {
    const auto& settings = settings_get();
    static int applied_zone = -1;
    if (applied_zone != settings.timezone) {
        if (setenv("TZ", night_timezone_rule(settings.timezone), 1) != 0) return {};
        tzset();
        applied_zone = settings.timezone;
    }
    const time_t epoch = night_clock_epoch();
    // Never black out the device based on the unsynchronized boot epoch.
    if (epoch < 1704067200) return {};
    struct tm local{};
    if (!localtime_r(&epoch, &local)) return {};
    const auto minute = uint16_t(local.tm_hour * 60 + local.tm_min);
    return {true, minute, night_policy::active(settings, true, minute)};
}
