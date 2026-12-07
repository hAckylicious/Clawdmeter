#pragma once

// Optional audio output, used for the session-reset chime. S3 ports use the
// ES8311 codec; current standalone C6 ports have no audio implementation.
// Report actual initialization success so UI never offers a fake sound toggle.
//
// Playback is non-blocking: sound_hal_play_reset() only *queues* the chime and
// returns immediately; sound_hal_tick() (called every loop) advances the notes
// so the LVGL render loop never stalls.

void sound_hal_init(void);
void sound_hal_tick(void);
void sound_hal_play_reset(void);
bool sound_hal_available(void);  // weak default false, no hardware access
