#include "../src/button_gestures.h"
#include "../src/square_rotation.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <initializer_list>

struct Buttons {
    ButtonGestures state;
    uint32_t now = 0;
    int rotations = 0, resets = 0, normal = 0;
    void tick(bool boot, bool held = false, bool down = false, bool short_press = false,
              uint32_t elapsed = 10) {
        now += elapsed;
        auto a = state.update(now, boot, held, down, short_press);
        rotations += a.rotate;
        resets += a.reset_wifi;
        normal += a.power_short;
        assert(!(a.rotate && a.power_short));
        assert(!(a.rotate && a.reset_wifi));
    }
    void hold(bool boot, uint32_t duration, bool power = false) {
        for (uint32_t ms = 0; ms < duration; ms += 10) tick(boot, power);
    }
};

static void gestures() {
    { // BOOT alone: never reset while held, only after release and guard.
        Buttons b;
        b.hold(true, 5000);
        assert(b.resets == 0);
        b.hold(false, 200);
        assert(b.resets == 0);
        b.hold(false, 500);
        assert(b.resets == 1);
        b.hold(false, 1000);
        assert(b.resets == 1);
    }
    { // Short BOOT does nothing destructive, including contact bounce.
        Buttons b;
        b.hold(true, 500);
        b.tick(false); b.tick(true); b.tick(false); b.tick(true);
        b.hold(false, 1000);
        assert(b.resets == 0);
    }
    for (bool release_boot_first : {false, true}) {
        Buttons b;
        b.hold(true, 4000);
        b.tick(true, true, true);
        if (release_boot_first) b.hold(false, 500, true);
        b.tick(!release_boot_first, false, false, true);
        b.hold(!release_boot_first, 5000);
        b.hold(false, 1000);
        assert(b.rotations == 1 && b.resets == 0 && b.normal == 0);
    }
    { // Repeat four taps while BOOT remains held.
        Buttons b;
        b.hold(true, 100);
        for (int i = 0; i < 4; i++) {
            b.tick(true, true, true);
            b.hold(true, 100, true);
            b.tick(true, false, false, true);
            b.hold(true, 100);
        }
        b.hold(true, 5000);
        b.hold(false, 1000);
        assert(b.rotations == 4 && b.resets == 0 && b.normal == 0);
    }
    { // A long PWR hold is not a short press but still blocks WLAN reset.
        Buttons b;
        b.hold(true, 100);
        b.tick(true, true, true);
        b.hold(true, 4000, true);
        b.hold(false, 500, true);
        b.hold(false, 1000);
        assert(b.resets == 0 && b.rotations == 0 && b.normal == 0);
    }
    { // A complete quick PWR tap latched between PMU polls.
        Buttons b;
        b.hold(true, 100);
        b.tick(true, false, true, true);
        b.hold(true, 5000);
        b.hold(false, 1000);
        assert(b.rotations == 1 && b.resets == 0 && b.normal == 0);
    }
    { // A chord during BOOT debounce must cancel the entire later hold.
        Buttons b;
        b.tick(true, false, true, true);
        b.hold(true, 5000);
        b.hold(false, 1000);
        assert(b.rotations == 1 && b.resets == 0);
    }
    { // Late polled PWR edge after BOOT release cancels a pending reset.
        Buttons b;
        b.hold(true, 4000);
        b.hold(false, 100);
        b.tick(false, false, true, true);
        b.hold(false, 1000);
        assert(b.rotations == 1 && b.resets == 0);
    }
    { // Normal PWR returns after a chord; subsequent BOOT-alone can reset.
        Buttons b;
        b.hold(true, 100);
        b.tick(true, false, true, true);
        b.hold(false, 1000);
        b.tick(false, false, false, true);
        assert(b.normal == 1);
        b.hold(true, 4000);
        b.hold(false, 1000);
        assert(b.resets == 1);
    }
    { // PMU reports the short-press IRQ after both physical keys were released.
        Buttons b;
        b.hold(true, 100);
        b.tick(true, true, true);
        b.hold(false, 100, true);
        b.hold(false, 100);
        b.tick(false, false, false, true);
        b.hold(false, 1000);
        assert(b.rotations == 1 && b.normal == 0 && b.resets == 0);
    }
    { // Millis wraparound.
        Buttons b;
        b.now = UINT32_MAX - 1500;
        b.hold(true, 4000);
        b.hold(false, 1000);
        assert(b.resets == 1);
    }
}

static void rotation() {
    const int size = 480;
    // Every pixel and every quadrant: touch is exactly the display inverse.
    for (uint8_t r = 0; r < 4; r++) {
        for (int y = 0; y < size; y++) {
            for (int x = 0; x < size; x++) {
                auto p = square_rotation::point(x, y, size, r);
                auto t = square_rotation::touch(p.x, p.y, size, r);
                assert(t.x == x && t.y == y);
            }
        }
        // Test narrow, full-width and edge flushes, sliced into two-row tiles.
        for (auto src : {square_rotation::Area{0, 0, 480, 20}, {2, 4, 6, 8},
                         {476, 460, 4, 20}, {0, 478, 480, 2}}) {
            uint16_t input[480 * 20], output[480 * 2];
            for (int i = 0; i < src.w * src.h; i++) input[i] = i;
            for (int row = 0; row < src.h; row += 2) {
                auto dst = square_rotation::area(src.x, src.y + row, src.w, 2, size, r);
                assert((dst.x | dst.y | dst.w | dst.h) % 2 == 0);
                assert(dst.x >= 0 && dst.y >= 0);
                assert(dst.x + dst.w <= size && dst.y + dst.h <= size);
                square_rotation::pixels(input + row * src.w, output, src.w, 2, r);
                for (int y = 0; y < 2; y++) {
                    for (int x = 0; x < src.w; x++) {
                        auto p = square_rotation::point(src.x + x, src.y + row + y, size, r);
                        int index = (p.y - dst.y) * dst.w + p.x - dst.x;
                        assert(index >= 0 && index < src.w * 2);
                        assert(output[index] == input[(row + y) * src.w + x]);
                    }
                }
            }
        }
    }
    uint8_t r = 0;
    for (int i = 0; i < 4; i++) r = (r + 3) & 3;
    assert(r == 0);
}

int main() {
    gestures();
    rotation();
    puts("PASS: button safety, release order, debounce, wraparound, all rotation/touch mappings");
}
