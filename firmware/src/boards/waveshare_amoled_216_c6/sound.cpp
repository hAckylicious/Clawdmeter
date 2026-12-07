#include "../../hal/sound_hal.h"

// This board has an ES8311 codec and speaker, but the standalone C6 port
// currently has no audio implementation. These stubs do NOT mean the
// hardware lacks sound; restoring its codec/I2S driver is separate work.

void sound_hal_init(void) {}
void sound_hal_tick(void) {}
void sound_hal_play_reset(void) {}
