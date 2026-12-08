#pragma once
#include "../notice.h"

// Optional audio output for near-full, available and login notifications.
// S3 and C6 2.16 use ES8311; C6 1.8 remains unsupported.
// Report actual initialization success so UI never offers a fake sound toggle.
//
// Playback is non-blocking: sound_hal_play_reset() only *queues* the chime and
// returns immediately. sound_hal_tick() runs main-loop codec/amp operations;
// the worker streams bounded integer PCM without Wire or a full-clip buffer.

void sound_hal_init(void);
void sound_hal_tick(void);
void sound_hal_play_reset(void);
bool sound_hal_available(void);  // weak default false, no hardware access
bool sound_hal_play_notice(Notice kind);  // main-loop call, false when busy/unavailable
SoundRequestResult sound_hal_request_notice(Notice kind);  // detailed result, same queue
void sound_hal_stop(void);               // cancels/mutes; optional weak no-op
