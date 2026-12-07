#pragma once
#include "settings_state.h"

namespace animation_policy {
inline uint8_t next_favorite(uint16_t mask, uint8_t current) {
    for (uint8_t step = 1; step <= settings_state::ANIMATION_COUNT; ++step) {
        const uint8_t next = (current + step) % settings_state::ANIMATION_COUNT;
        if (mask & (1U << next)) return next;
    }
    return 0;
}
}  // namespace animation_policy
