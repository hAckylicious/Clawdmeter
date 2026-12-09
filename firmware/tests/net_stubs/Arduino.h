#pragma once
#include <stdint.h>
#include <string>

extern uint32_t fake_ms;
inline uint32_t millis() { return fake_ms; }
inline void delay(uint32_t ms) { fake_ms += ms; }
inline void configTzTime(const char*, const char*, const char*) {}

class String : public std::string {
public:
    using std::string::string;
    String(const std::string& text) : std::string(text) {}
};

struct FakeSerial {
    int printf(const char*, ...) { return 0; }
    void println(const char*) {}
};
inline FakeSerial Serial;
