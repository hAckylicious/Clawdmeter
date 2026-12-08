#pragma once
#include <stdint.h>
#include "notice.h"

// Board-agnostic ES8311 + I2S chime engine. A board's sound.cpp fills in a
// ChimeConfig (its I2S pins, codec address, volume, and a power-amp enable
// hook) and calls chime_init() once. Small integer tones stream in a bounded
// one-shot worker; no whole-clip render buffer, FPU or microphone capture.
// All entry points and codec/amp I2C operations belong to the main loop;
// the worker only writes I2S and publishes its completion atomically.
//
// amp_enable is the only part that differs structurally between boards: the
// 2.16 toggles a GPIO, the 1.8 drives an XCA9554 expander line. May be null.

typedef void (*amp_enable_fn)(bool on);

struct ChimeConfig {
    int          mclk, bclk, ws, dout, din;  // I2S GPIOs
    int          sample_rate;                // 11025 (C6) or 44100 (S3)
    uint8_t      es8311_addr;                // codec I2C address (0x18)
    uint8_t      volume;                     // 0..100
    amp_enable_fn amp_enable;                // power-amp on/off hook (nullable)
};

// Bring up I2S + the ES8311 codec. Returns true on success; false leaves the
// engine inert (chime_play becomes a no-op). Wire/I2C must already be up.
bool chime_init(const ChimeConfig& cfg);

// Queue the ascending "available" tone (non-blocking). No-op if not ready
// or already playing.
void chime_play(void);
bool chime_play_notice(Notice kind);  // false if unavailable/busy, no backlog
SoundRequestResult chime_request_notice(Notice kind);  // precise admission result
bool chime_available(void);
void chime_stop(void);               // cancels pending/active playback, mutes now

// Starts queued work and completes main-loop-only codec/amp lifecycle.
void chime_tick(void);
