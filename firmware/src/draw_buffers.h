#pragma once
#include <stddef.h>
#include <stdint.h>

// The HAL flush is synchronous: a second buffer cannot overlap a transfer.
// PSRAM ports keep their existing allocation; internal-RAM ports use a small
// single strip so display buffers do not crowd out the audio/TLS headroom.
namespace draw_buffers {
struct Plan {
    size_t lines;
    bool double_buffer;
    size_t bytes_per_buffer;
    constexpr size_t total_bytes() const {
        return bytes_per_buffer * (double_buffer ? 2 : 1);
    }
};

constexpr Plan plan(size_t width, bool has_psram) {
    return {has_psram ? size_t(40) : size_t(10), has_psram,
            width * (has_psram ? 40 : 10) * sizeof(uint16_t)};
}
}  // namespace draw_buffers
