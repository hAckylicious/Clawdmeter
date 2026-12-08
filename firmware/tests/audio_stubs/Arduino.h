#pragma once
#include "../settings_stubs/Arduino.h"
#include "state.h"
static constexpr int pdPASS = 1;
inline int xTaskCreatePinnedToCore(void (*fn)(void*), const char*, uint32_t stack,
                                  void*, int, void*, int) {
    fake_audio::main_only();
    assert(stack == 4096);
    ++fake_audio::creates;
    if (!fake_audio::task_ok) return 0;
    assert(!fake_audio::task);
    fake_audio::task = fn;
    return pdPASS;
}
inline void vTaskDelete(void*) { assert(fake_audio::worker); }
