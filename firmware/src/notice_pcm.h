#pragma once
#include "notice.h"
#include <stdint.h>

// Small integer-only DDS tones: no FPU, whole-clip buffer or downloaded audio.
namespace notice_pcm {
struct Note { uint16_t hz, ms; };

// Short two-phrase instrumental excerpt, transposed to A5..F#6 for the small
// speaker. Compact pitch/rhythm notation only: no recording, lyrics or PCM blob.
// Letter-note reference: https://noobnotes.net/never-gonna-give-rick-astley/
// A..F map to A5 B5 C#6 D6 E6 F#6; '_' is the phrase gap. Each unit is 200 ms.
static constexpr char boot_pitches[] = "ABDBFFE_ABDBEEDCB";
static constexpr char boot_units[] = "11212241112122214";
static constexpr uint16_t boot_hz[] = {880, 988, 1109, 1175, 1319, 1480};
static_assert(sizeof(boot_pitches) == sizeof(boot_units), "Boot score lengths differ");
static_assert((sizeof(boot_pitches) - 1) * 2 < 256, "Boot score index is uint8_t");

inline uint8_t count(Notice kind) {
    return kind == Notice::NearFull ? 2 : kind == Notice::Available ? 3 :
           kind == Notice::Login ? 5 : kind == Notice::Boot ? (sizeof(boot_pitches) - 1) * 2 : 0;
}
inline Note note(Notice kind, uint8_t index) {
    static constexpr Note near[] = {{720, 100}, {540, 140}};
    static constexpr Note free[] = {{523, 100}, {659, 100}, {784, 160}};
    // Three equal high beeps with clear gaps distinguish Login from NearFull's
    // two adjacent falling notes and Available's adjacent rising notes. Keep
    // the 720-Hz pitch confirmed audible on the C6; 440/330 Hz was inaudible.
    static constexpr Note login[] = {{720, 100}, {0, 100}, {720, 100}, {0, 100}, {720, 100}};
    if (index >= count(kind)) return {0, 0};
    if (kind == Notice::Boot) {
        // A short gap articulates adjacent/repeated notes. Even the phrase
        // rest is split the same way, so the full score stays exactly 6 s.
        if (index & 1) return {0, 25};
        const uint8_t i = index / 2;
        const char pitch = boot_pitches[i];
        const uint16_t hz = pitch >= 'A' && pitch <= 'F' ? boot_hz[pitch - 'A'] : 0;
        return {hz, uint16_t((boot_units[i] - '0') * 200 - 25)};
    }
    return kind == Notice::NearFull ? near[index] : kind == Notice::Available ? free[index] : login[index];
}

class Tone {
public:
    Tone(Note n, uint32_t rate) : hz_(n.hz), frames_(rate * n.ms / 1000),
        attack_(rate / 100), release_(rate / 40),
        step_(rate ? uint32_t((uint64_t(n.hz) << 32) / rate) : 0) {}
    uint32_t frames() const { return frames_; }
    int16_t next() {
        if (position_ >= frames_) return 0;
        static constexpr int16_t sine[] = {0,6393,12539,18204,23170,27245,30273,32137,
            32767,32137,30273,27245,23170,18204,12539,6393,
            0,-6393,-12539,-18204,-23170,-27245,-30273,-32137,
            -32767,-32137,-30273,-27245,-23170,-18204,-12539,-6393};
        int32_t amplitude = 4500;  // headroom: about -17 dBFS before codec volume
        if (attack_ && position_ < attack_) amplitude = amplitude * int32_t(position_) / int32_t(attack_);
        if (release_ && frames_ - position_ <= release_) {
            amplitude = amplitude * int32_t(frames_ - position_ - 1) / int32_t(release_);
        }
        const int16_t sample = hz_ ? int16_t(int32_t(sine[phase_ >> 27]) * amplitude / 32767) : 0;
        phase_ += step_;
        ++position_;
        return sample;
    }
private:
    uint16_t hz_;
    uint32_t frames_, attack_, release_, step_;
    uint32_t phase_ = 0, position_ = 0;
};
}  // namespace notice_pcm
