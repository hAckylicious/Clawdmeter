#include "chime.h"
#include <Arduino.h>
#include "ESP_I2S.h"
#include "es8311.h"
#include "notice_pcm.h"
#include <atomic>
#include <string.h>
#include <esp_heap_caps.h>

// Shared ES8311 chime engine. See chime.h. Adapted from the original 2.16
// sound.cpp so the ports share codec setup, short integer tone patterns and
// the non-blocking playback lifecycle. Original bell PCM stays unused in source.

static I2SClass      i2s;
static ChimeConfig   cfg;
static bool          ready   = false;
static bool playing = false;
static bool output_enabled = false;
static bool output_fault = false;
static Notice pending = Notice::None, active_notice = Notice::None;
static uint32_t pending_since = 0;
static es8311_handle_t codec = nullptr;
static std::atomic<bool> cancelled{false}, done{false};
static std::atomic<bool> write_failed{false};
// Worker publishes these before done.store(release); main reads only after
// acquiring completion. They are never inspected during active playback.
static uint32_t completed_bytes = 0, completed_peak = 0;
static constexpr size_t CHUNK_FRAMES = 192;
static constexpr size_t DMA_FRAMES = 6 * 240;
static constexpr size_t TASK_STACK_BYTES = 4096;
// Audio admission only: worker stack plus a modest TCB/allocator margin.
// This is NOT a TLS reserve or an assurance of simultaneous HTTPS headroom.
// The actual task allocation can still fail and must remain fail-closed.
static constexpr size_t TASK_ALLOC_HEADROOM = TASK_STACK_BYTES + 1024;

static const char* notice_name(Notice kind) {
    switch (kind) {
    case Notice::NearFull: return "near_full";
    case Notice::Available: return "available";
    case Notice::Login: return "login";
    case Notice::Boot: return "boot";
    default: return "none";
    }
}

static bool es8311_setup(void) {
    codec = es8311_create(0, cfg.es8311_addr);   // I2C port 0 (shared Wire bus)
    if (!codec) return false;
    // mclk_inverted, sclk_inverted, mclk_from_mclk_pin, mclk_frequency, sample_frequency
    const es8311_clock_config_t clk = {
        false, false, true, cfg.sample_rate * 256, cfg.sample_rate
    };
    if (es8311_init(codec, &clk, ES8311_RESOLUTION_16, ES8311_RESOLUTION_16) != ESP_OK ||
        es8311_voice_volume_set(codec, cfg.volume, nullptr) != ESP_OK) return false;
    if (!cfg.amp_enable && es8311_voice_mute(codec, true) != ESP_OK) return false;
    return true;
}

static bool output_on(bool on) {
    if (output_fault) return false;
    if (output_enabled == on) return true;
    if (cfg.amp_enable) cfg.amp_enable(on);
    else if (!codec || es8311_voice_mute(codec, !on) != ESP_OK) {
        ready = false;
        output_fault = true;
        return false;
    }
    output_enabled = on;
    return true;
}

static void chime_task(void* arg) {
    (void)arg;
    int16_t chunk[CHUNK_FRAMES * 2];  // 768 bytes, bounded worker-stack use
    const Notice kind = active_notice;
    uint32_t bytes_written = 0, peak = 0;
    for (uint8_t i = 0; i < notice_pcm::count(kind) && !cancelled.load(); ++i) {
        notice_pcm::Tone tone(notice_pcm::note(kind, i), cfg.sample_rate);
        for (uint32_t n = 0; n < tone.frames() && !cancelled.load();) {
            size_t count = 0;
            for (; count < CHUNK_FRAMES && n < tone.frames(); ++count, ++n) {
                chunk[count * 2] = chunk[count * 2 + 1] = tone.next();
                const int32_t sample = chunk[count * 2];
                const uint32_t magnitude = sample < 0 ? -sample : sample;
                if (magnitude > peak) peak = magnitude;
            }
            const size_t bytes = count * 2 * sizeof(int16_t);
            if (i2s.write((uint8_t*)chunk, bytes) != bytes) {
                write_failed.store(true); cancelled.store(true); break;
            }
            bytes_written += bytes;
        }
    }
    // Queue enough silence to drain every prior note from the TX DMA queue.
    // No Wire/codec/amp operation may run on this worker.
    memset(chunk, 0, sizeof(chunk));
    for (size_t n = 0; n < DMA_FRAMES && !cancelled.load(); n += CHUNK_FRAMES) {
        if (i2s.write((uint8_t*)chunk, sizeof(chunk)) != sizeof(chunk)) {
            write_failed.store(true); break;
        }
        bytes_written += sizeof(chunk);
    }
    completed_bytes = bytes_written;
    completed_peak = peak;
    done.store(true, std::memory_order_release);
    vTaskDelete(nullptr);
}

bool chime_init(const ChimeConfig& c) {
    if (ready) return true;
    if (c.sample_rate != 11025 && c.sample_rate != 44100) return false;
    cfg = c;
    if (cfg.amp_enable) cfg.amp_enable(false);   // amp off until we play

    i2s.setPins(cfg.bclk, cfg.ws, cfg.dout, -1, cfg.mclk);  // TX only: no RX DMA/mic capture
    if (!i2s.begin(I2S_MODE_STD, cfg.sample_rate, I2S_DATA_BIT_WIDTH_16BIT,
                   I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) {
        Serial.println("chime: I2S init failed");
        i2s.end();
        return false;
    }
    if (!es8311_setup()) {
        Serial.println("chime: ES8311 init failed");
        if (codec) { es8311_delete(codec); codec = nullptr; }
        i2s.end();
        return false;
    }
    ready = true;
    Serial.println("chime: ES8311 ready");
    return true;
}

void chime_play(void) {
    chime_play_notice(Notice::Available);
}

bool chime_play_notice(Notice kind) {
    return chime_request_notice(kind) == SoundRequestResult::Queued;
}

SoundRequestResult chime_request_notice(Notice kind) {
    if (!ready) return SoundRequestResult::Unavailable;
    if (playing || pending != Notice::None) return SoundRequestResult::Busy;
    if (!notice_pcm::count(kind)) return SoundRequestResult::Invalid;
    const size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (largest < TASK_ALLOC_HEADROOM) {
        Serial.printf("chime: request blocked: largest_internal=%u required=%u\n",
                      (unsigned)largest, (unsigned)TASK_ALLOC_HEADROOM);
        return SoundRequestResult::LowMemory;
    }
    pending = kind;
    pending_since = millis();
    Serial.printf("chime: queued kind=%s largest_internal=%u\n", notice_name(kind), (unsigned)largest);
    return SoundRequestResult::Queued;
}

bool chime_available(void) { return ready; }

void chime_stop(void) {
    if (pending != Notice::None || (playing && !cancelled.load()))
        Serial.printf("chime: cancelled kind=%s\n", notice_name(pending != Notice::None ? pending : active_notice));
    pending = Notice::None;
    cancelled.store(true);
    output_on(false);  // main-loop-only I2C; immediate silence on mute/shutdown
}

void chime_tick(void) {
    if (playing && done.exchange(false, std::memory_order_acquire)) {
        const bool failed = write_failed.exchange(false);
        Serial.printf("chime: done kind=%s bytes=%u pcm_peak=%u cancelled=%u write_failed=%u\n",
                      notice_name(active_notice), (unsigned)completed_bytes, (unsigned)completed_peak,
                      (unsigned)cancelled.load(), (unsigned)failed);
        output_on(false);
        playing = false;
        if (failed) {
            ready = false;
            Serial.println("chime: I2S write failed; audio disabled");
        }
    }
    if (!ready || playing || pending == Notice::None) return;
    if (millis() - pending_since > 1000) {
        Serial.printf("chime: expired kind=%s\n", notice_name(pending));
        pending = Notice::None; return;
    }
    const size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (largest < TASK_ALLOC_HEADROOM) {
        Serial.printf("chime: startup blocked kind=%s largest_internal=%u required=%u\n",
                      notice_name(pending), (unsigned)largest, (unsigned)TASK_ALLOC_HEADROOM);
        pending = Notice::None;  // worker no longer fits; never queue a late chime
        return;
    }
    active_notice = pending;
    pending = Notice::None;
    cancelled.store(false);
    done.store(false);
    write_failed.store(false);
    if (!output_on(true)) {
        Serial.printf("chime: output enable failed kind=%s\n", notice_name(active_notice));
        return;
    }
    playing = true;
    if (xTaskCreatePinnedToCore(chime_task, "chime", TASK_STACK_BYTES, nullptr, 2, nullptr, 0) != pdPASS) {
        playing = false;
        output_on(false);
        Serial.printf("chime: task allocation failed kind=%s\n", notice_name(active_notice));
    } else {
        Serial.printf("chime: task created kind=%s\n", notice_name(active_notice));
    }
}
