#pragma once
#include <stdint.h>

// Alert metadata is populated only from validated on-device poll headers.
// Legacy HTTP /usage input never supplies it and never drives notifications.
struct LimitWindow {
    float percent = 0;
    int64_t reset_at = 0;
};

struct UsageLimits {
    bool valid = false;
    bool request_allowed = false;
    int64_t observed_at = 0;
    LimitWindow session;
    LimitWindow weekly;
};
