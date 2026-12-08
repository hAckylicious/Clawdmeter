#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace poll_validation {
inline bool fraction(const char* text, float& percent) {
    if (!text || !*text) return false;
    size_t length = 0;
    for (const char* p = text; *p; ++p) {
        if (++length > 32 || !((*p >= '0' && *p <= '9') || *p == '.' ||
            *p == 'e' || *p == 'E' || *p == '+' || *p == '-')) return false;
    }
    char* end = nullptr;
    const double value = strtod(text, &end);
    // Consumer headers are fractions; allow bounded overage, not NaN/Inf,
    // malformed text or arbitrary huge values that could trigger fake alerts.
    if (end == text || *end || !isfinite(value) || value < 0 || value > 10) return false;
    percent = float(value * 100);
    return true;
}

inline bool reset_epoch(const char* text, int64_t& epoch) {
    if (!text || !*text) return false;
    uint64_t value = 0;
    uint8_t digits = 0;
    for (const char* p = text; *p; ++p) {
        if (++digits > 10 || *p < '0' || *p > '9' || value > 4102444800ULL / 10) return false;
        value = value * 10 + uint64_t(*p - '0');
        if (value > 4102444800ULL) return false;
    }
    if (value < 1700000000ULL) return false;
    epoch = int64_t(value);
    return true;
}

inline bool usable_status(int http_status) {
    return (http_status >= 200 && http_status < 300) || http_status == 429;
}

inline bool permanent_refresh_rejection(int http_status, const char* error_code) {
    return (http_status == 400 || http_status == 401) && error_code &&
           strcmp(error_code, "invalid_grant") == 0;
}
}  // namespace poll_validation
