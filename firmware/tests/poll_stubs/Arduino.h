#pragma once
#include <string>
#include <cstring>
#include <stdint.h>
#include "../settings_stubs/Arduino.h"

// Minimal, synthetic String adapter. No Arduino runtime, device or credentials.
class String {
public:
    String(const char* text = "") : value_(text) {}
    String(std::string text) : value_(text) {}
    const char* c_str() const { return value_.c_str(); }
    size_t length() const { return value_.size(); }
    friend String operator+(const char* a, const String& b) { return String(std::string(a) + b.value_); }
private:
    std::string value_;
};
inline size_t fake_strlcpy(char* to, const char* from, size_t count) {
    const size_t length = strlen(from);
    if (count) { const size_t copied = length < count - 1 ? length : count - 1; memcpy(to, from, copied); to[copied] = 0; }
    return length;
}
#define strlcpy fake_strlcpy
