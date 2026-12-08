#pragma once
#include "state.h"
static constexpr int I2S_MODE_STD = 0, I2S_DATA_BIT_WIDTH_16BIT = 16,
    I2S_SLOT_MODE_STEREO = 2, I2S_STD_SLOT_BOTH = 3;
class I2SClass {
public:
    void setPins(int, int, int, int din, int) {
        fake_audio::main_only(); assert(din == -1);  // no microphone/RX DMA
    }
    bool begin(int, int rate, int, int, int) {
        fake_audio::main_only(); assert(rate == 11025); return fake_audio::i2s_ok;
    }
    void end() { fake_audio::main_only(); ++fake_audio::ends; }
    size_t write(uint8_t* data, size_t count) {
        assert(fake_audio::worker && count <= 768 && count % 4 == 0);
        fake_audio::bytes += count;
        if (fake_audio::capture_pcm) {
            const auto* samples = reinterpret_cast<const int16_t*>(data);
            fake_audio::pcm.insert(fake_audio::pcm.end(), samples, samples + count / sizeof(int16_t));
        }
        for (size_t i = 0; i < count; ++i) if (data[i]) fake_audio::nonzero = true;
        if (fake_audio::on_write) fake_audio::on_write();
        return fake_audio::write_ok ? count : 0;
    }
};
