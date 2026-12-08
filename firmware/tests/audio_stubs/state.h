#pragma once
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <vector>
namespace fake_audio {
inline bool worker = false, i2s_ok = true, codec_create_ok = true,
    codec_ok = true, volume_ok = true, mute_ok = true, task_ok = true, write_ok = true;
inline bool muted = false, nonzero = false;
inline int ends = 0, deletes = 0, mute_calls = 0, creates = 0;
inline size_t bytes = 0, largest = 200 * 1024;
inline void (*task)(void*) = nullptr;
inline void (*on_write)() = nullptr;
inline bool capture_pcm = false;
inline std::vector<int16_t> pcm;
inline void main_only() { assert(!worker); }
inline void run() {
    assert(task && !worker);
    auto fn = task; task = nullptr;
    worker = true; fn(nullptr); worker = false;
}
}
