#ifdef NDEBUG
#error "Native tests require -UNDEBUG."
#endif
#include "../src/draw_buffers.h"
#include <assert.h>
#include <stdio.h>
#include <initializer_list>

static_assert(draw_buffers::plan(480, false).total_bytes() == 9600);
static_assert(draw_buffers::plan(368, false).total_bytes() == 7360);
static_assert(draw_buffers::plan(480, true).total_bytes() == 76800);
static_assert(draw_buffers::plan(368, true).total_bytes() == 58880);

int main() {
    for (size_t width : {size_t(368), size_t(480)}) {
        for (bool psram : {false, true}) {
            const auto p = draw_buffers::plan(width, psram);
            assert(p.lines % 2 == 0 && p.lines >= 2);  // two-row rotated flushes
            assert(p.double_buffer == psram);
            assert(p.bytes_per_buffer == width * p.lines * 2);
            if (!psram) assert(width * 20 * 2 * 2 - p.total_bytes() == width * 60);
        }
    }
    puts("PASS: internal-RAM single 10-line strips, exact savings, S3 PSRAM allocation unchanged");
}
