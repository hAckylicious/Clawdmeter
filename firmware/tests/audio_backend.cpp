#ifdef NDEBUG
#error "Native tests require -UNDEBUG."
#endif
#include "../src/chime.h"
#include "../src/es8311.h"
#include "../src/notice_pcm.h"
#include "audio_stubs/state.h"
#include <stdio.h>
#include <string.h>
#include <initializer_list>

uint32_t fake_ms = 0;
static int amp_on = 0, amp_off = 0;
static void amp(bool on) { fake_audio::main_only(); on ? ++amp_on : ++amp_off; }
extern "C" {
es8311_handle_t es8311_create(unsigned int, uint16_t) {
    fake_audio::main_only(); return fake_audio::codec_create_ok ? (void*)uintptr_t(1) : nullptr;
}
esp_err_t es8311_init(es8311_handle_t, const es8311_clock_config_t*, es8311_resolution_t, es8311_resolution_t) {
    fake_audio::main_only(); return fake_audio::codec_ok ? ESP_OK : ESP_FAIL;
}
esp_err_t es8311_voice_volume_set(es8311_handle_t, int volume, int*) {
    fake_audio::main_only(); assert(volume == 60); return fake_audio::volume_ok ? ESP_OK : ESP_FAIL;
}
esp_err_t es8311_voice_mute(es8311_handle_t, bool mute) {
    fake_audio::main_only(); ++fake_audio::mute_calls;
    if (!fake_audio::mute_ok) return ESP_FAIL;
    fake_audio::muted = mute; return ESP_OK;
}
void es8311_delete(es8311_handle_t) { fake_audio::main_only(); ++fake_audio::deletes; }
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const bool with_amp = strcmp(argv[1], "amp") == 0 || strcmp(argv[1], "all-notices-amp") == 0;
    if (strcmp(argv[1], "i2s-fail") == 0) fake_audio::i2s_ok = false;
    if (strcmp(argv[1], "create-fail") == 0) fake_audio::codec_create_ok = false;
    if (strcmp(argv[1], "codec-fail") == 0) fake_audio::codec_ok = false;
    if (strcmp(argv[1], "volume-fail") == 0) fake_audio::volume_ok = false;
    if (strcmp(argv[1], "mute-fail") == 0) fake_audio::mute_ok = false;
    const bool fail_init = strstr(argv[1], "fail") != nullptr;
    const ChimeConfig cfg = {19, 20, 22, 23, -1, 11025, 0x18, 60, with_amp ? amp : nullptr};
    assert(chime_init(cfg) == !fail_init);
    assert(chime_available() == !fail_init);
    assert(fake_audio::creates == 0 && fake_audio::bytes == 0);  // driver init itself stays silent
    if (fail_init) {
        assert(chime_request_notice(Notice::NearFull) == SoundRequestResult::Unavailable);
        assert(!chime_play_notice(Notice::NearFull));
        assert(fake_audio::ends == 1);
        puts("PASS: audio init failure leaves inert and releases I2S");
        return 0;
    }
    assert(with_amp ? amp_off == 1 : fake_audio::muted);
    if (strcmp(argv[1], "boot-cancel") == 0) {
        assert(chime_request_notice(Notice::Boot) == SoundRequestResult::Queued);
        chime_tick();
        fake_audio::on_write = [] {
            fake_audio::on_write = nullptr;
            fake_audio::worker = false;
            chime_stop();  // main-loop mute/night/shutdown while the jingle runs
            fake_audio::worker = true;
        };
        fake_audio::run(); chime_tick();
        assert(fake_audio::bytes == 768 && fake_audio::muted && chime_available());
        assert(!fake_audio::task);
        assert(chime_request_notice(Notice::Available) == SoundRequestResult::Queued);
        chime_stop();
        puts("PASS: long boot jingle cancels immediately, no remaining notes/backlog, next notice still admitted");
        return 0;
    }
    if (strcmp(argv[1], "boot-expire") == 0) {
        assert(chime_request_notice(Notice::Boot) == SoundRequestResult::Queued);
        fake_ms += 1001; chime_tick();
        assert(!fake_audio::task && fake_audio::creates == 0 && fake_audio::bytes == 0);
        for (int i = 0; i < 100; ++i) chime_tick();
        assert(!fake_audio::task && fake_audio::muted);
        puts("PASS: expired queued boot jingle is consumed, never starts late");
        return 0;
    }
    if (strncmp(argv[1], "all-notices", 11) == 0) {
        assert(notice_pcm::count(Notice::NearFull) == 2);
        assert(notice_pcm::note(Notice::NearFull, 0).hz == 720 &&
               notice_pcm::note(Notice::NearFull, 1).hz == 540);
        assert(notice_pcm::count(Notice::Available) == 3);
        assert(notice_pcm::note(Notice::Available, 0).hz == 523 &&
               notice_pcm::note(Notice::Available, 1).hz == 659 &&
               notice_pcm::note(Notice::Available, 2).hz == 784);
        fake_audio::capture_pcm = true;
        for (int repeat = 0; repeat < 3; ++repeat) {
            for (Notice kind : {Notice::NearFull, Notice::Available, Notice::Login, Notice::Boot}) {
                fake_audio::pcm.clear();
                assert(chime_request_notice(kind) == SoundRequestResult::Queued);
                chime_tick();
                assert(fake_audio::task && (with_amp || !fake_audio::muted));
                fake_audio::run(); chime_tick();
                assert(chime_available() && !fake_audio::task && (with_amp || fake_audio::muted));
                size_t frame = 0;
                for (uint8_t i = 0; i < notice_pcm::count(kind); ++i) {
                    const auto note = notice_pcm::note(kind, i);
                    if (kind == Notice::Login) {
                        static constexpr uint16_t pitches[] = {720, 0, 720, 0, 720};
                        static constexpr uint16_t durations[] = {100, 100, 100, 100, 100};
                        assert(notice_pcm::count(kind) == 5);
                        assert(note.hz == pitches[i] && note.ms == durations[i]);
                    }
                    const uint32_t frames = cfg.sample_rate * note.ms / 1000;
                    int peak = 0;
                    unsigned positive_crossings = 0;
                    int16_t previous = 0;
                    for (uint32_t n = 0; n < frames; ++n, ++frame) {
                        assert(frame * 2 + 1 < fake_audio::pcm.size());
                        const int16_t left = fake_audio::pcm[frame * 2], right = fake_audio::pcm[frame * 2 + 1];
                        assert(left == right);
                        const int magnitude = left < 0 ? -left : left;
                        if (magnitude > peak) peak = magnitude;
                        assert(magnitude <= 4500);
                        if (previous <= 0 && left > 0) ++positive_crossings;
                        previous = left;
                    }
                    if (!note.hz) assert(peak == 0 && positive_crossings == 0);
                    else {
                        assert(peak > 3000);
                        const unsigned expected = note.hz * frames / cfg.sample_rate;
                        assert(positive_crossings + 2 >= expected && positive_crossings <= expected + 2);
                    }
                }
                // The bounded DMA-drain loop rounds 1,440 frames up to 8x192.
                assert(fake_audio::pcm.size() == (frame + 1536) * 2);
                for (size_t i = frame * 2; i < fake_audio::pcm.size(); ++i) assert(fake_audio::pcm[i] == 0);
            }
        }
        puts("PASS: every complete notice repeated through real worker/I2S, login tones+pauses, frequency/peak/stereo/drain, reusable lifecycle");
        return 0;
    }
    if (strcmp(argv[1], "runtime-mute") == 0) {
        assert(chime_play_notice(Notice::Available)); chime_tick(); fake_audio::run();
        const int before = fake_audio::mute_calls;
        fake_audio::mute_ok = false; chime_tick();
        assert(!chime_available());
        for (int i = 0; i < 100; ++i) chime_stop();
        assert(fake_audio::mute_calls == before + 1);  // no repeated failing I2C spam
        puts("PASS: runtime codec failure disables audio without retrying I2C every loop");
        return 0;
    }
    assert(!chime_play_notice(Notice::None));
    assert(chime_request_notice(Notice::None) == SoundRequestResult::Invalid);
    fake_audio::largest = 4096;
    assert(chime_request_notice(Notice::NearFull) == SoundRequestResult::LowMemory);
    assert(!chime_play_notice(Notice::NearFull));
    fake_audio::largest = 5 * 1024 - 1;
    assert(chime_request_notice(Notice::NearFull) == SoundRequestResult::LowMemory);
    fake_audio::largest = 5 * 1024;
    assert(chime_request_notice(Notice::NearFull) == SoundRequestResult::Queued);
    assert(chime_request_notice(Notice::Login) == SoundRequestResult::Busy);
    chime_stop();
    fake_audio::largest = 64 * 1024;  // Old 100-KiB TLS guard used to reject this.
    assert(chime_request_notice(Notice::Available) == SoundRequestResult::Queued);
    chime_tick();
    assert(fake_audio::task);  // Real worker startup is allowed below old reserve.
    chime_stop();
    fake_audio::run(); chime_tick();
    fake_audio::largest = 200 * 1024;
    assert(chime_play_notice(Notice::NearFull));
    assert(!chime_play_notice(Notice::Login));
    chime_tick();
    assert(fake_audio::task && (with_amp ? amp_on == 2 : !fake_audio::muted));
    assert(chime_request_notice(Notice::Login) == SoundRequestResult::Busy);
    fake_audio::run();
    assert(!chime_play_notice(Notice::Login));
    chime_tick();
    assert(fake_audio::nonzero && fake_audio::bytes > 0);
    assert(with_amp ? amp_off == 3 : fake_audio::muted);

    assert(chime_play_notice(Notice::Available));
    chime_stop(); chime_tick();
    assert(!fake_audio::task);  // cancel pending; never replay it later
    assert(chime_play_notice(Notice::Available));
    fake_audio::largest = 4096;
    chime_tick();
    fake_audio::largest = 200 * 1024;
    chime_tick();
    assert(!fake_audio::task);  // heap-drop while queued consumes rather than defers
    assert(chime_play_notice(Notice::Available));
    fake_ms += 1001; chime_tick();
    assert(!fake_audio::task);  // never start an old request after a blocking poll

    assert(chime_play_notice(Notice::Available));
    fake_audio::task_ok = false; chime_tick();
    assert(!fake_audio::task && (with_amp || fake_audio::muted));
    fake_audio::task_ok = true;
    assert(chime_play_notice(Notice::Login)); chime_tick();
    fake_audio::on_write = [] {
        fake_audio::on_write = nullptr;
        fake_audio::worker = false;  // model a main-loop mute interleaving
        chime_stop();
        fake_audio::worker = true;
    };
    const auto before_cancel = fake_audio::bytes;
    fake_audio::run(); chime_tick();
    assert(fake_audio::bytes - before_cancel == 768);
    assert(with_amp || fake_audio::muted);

    assert(chime_play_notice(Notice::Available)); chime_tick();
    fake_audio::write_ok = false;
    fake_audio::run(); chime_tick();
    assert(!chime_available() && !chime_play_notice(Notice::Login));
    puts("PASS: real audio backend TX-only, main-loop I2C, bounded chunks, mute/cancel, heap/task/write failure, no backlog");
}
