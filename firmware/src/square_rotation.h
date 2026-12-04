#pragma once
#include <stdint.h>

// Clockwise quadrants, with an explicit inverse for touch coordinates.
namespace square_rotation {
struct Point { int32_t x, y; };
struct Area { int32_t x, y, w, h; };

inline Point point(int32_t x, int32_t y, int32_t size, uint8_t rotation) {
    switch (rotation & 3) {
    case 1: return {size - 1 - y, x};
    case 2: return {size - 1 - x, size - 1 - y};
    case 3: return {y, size - 1 - x};
    default: return {x, y};
    }
}

inline Point touch(int32_t x, int32_t y, int32_t size, uint8_t rotation) {
    return point(x, y, size, (4 - rotation) & 3);
}

inline Area area(int32_t x, int32_t y, int32_t w, int32_t h,
                 int32_t size, uint8_t rotation) {
    switch (rotation & 3) {
    case 1: return {size - y - h, x, h, w};
    case 2: return {size - x - w, size - y - h, w, h};
    case 3: return {y, size - x - w, h, w};
    default: return {x, y, w, h};
    }
}

inline void pixels(const uint16_t* src, uint16_t* dst, int32_t w, int32_t h,
                   uint8_t rotation) {
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            int32_t index;
            switch (rotation & 3) {
            case 1: index = x * h + h - 1 - y; break;
            case 2: index = (h - 1 - y) * w + w - 1 - x; break;
            case 3: index = (w - 1 - x) * h + y; break;
            default: index = y * w + x; break;
            }
            dst[index] = src[y * w + x];
        }
    }
}
}
