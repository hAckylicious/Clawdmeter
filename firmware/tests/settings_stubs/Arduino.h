#pragma once
#include <stdint.h>

extern uint32_t fake_ms;
inline uint32_t millis() { return fake_ms; }
struct FakeSerial {
    int printf(const char*, ...) { return 0; }
    void println(const char*) {}
};
inline FakeSerial Serial;
