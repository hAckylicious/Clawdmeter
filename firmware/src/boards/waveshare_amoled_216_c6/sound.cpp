#include "../../hal/sound_hal.h"
#include "../../chime.h"
#include "board.h"

// ES8311 + onboard speaker. The amp has no MCU enable line; the shared engine
// mutes its DAC between tones. Manual alert tones and the boot jingle have been
// confirmed audible on C6 2.16; concurrent audio/TLS stress testing remains open.

void sound_hal_init(void) {
    const ChimeConfig cfg = {SND_I2S_MCLK, SND_I2S_BCLK, SND_I2S_WS,
        SND_I2S_DOUT, SND_I2S_DIN, SND_SAMPLE_RATE, SND_ES8311_ADDR, 60, nullptr};
    chime_init(cfg);
}
void sound_hal_tick(void) { chime_tick(); }
void sound_hal_play_reset(void) { chime_play(); }
bool sound_hal_available(void) { return chime_available(); }
bool sound_hal_play_notice(Notice kind) { return chime_play_notice(kind); }
SoundRequestResult sound_hal_request_notice(Notice kind) { return chime_request_notice(kind); }
void sound_hal_stop(void) { chime_stop(); }
