#include "display_hal.h"
#include "power_hal.h"
#include "sound_hal.h"

bool __attribute__((weak)) display_hal_rotate_ccw(void) { return false; }
bool __attribute__((weak)) power_hal_pwr_is_held(void) { return false; }
bool __attribute__((weak)) power_hal_pwr_down(void) { return false; }
bool __attribute__((weak)) power_hal_can_shutdown(void) { return false; }
void __attribute__((weak)) power_hal_shutdown(void) {}
bool __attribute__((weak)) sound_hal_available(void) { return false; }
bool __attribute__((weak)) sound_hal_play_notice(Notice) { return false; }
SoundRequestResult __attribute__((weak)) sound_hal_request_notice(Notice kind) {
    if (!sound_hal_available()) return SoundRequestResult::Unavailable;
    return sound_hal_play_notice(kind) ? SoundRequestResult::Queued : SoundRequestResult::Busy;
}
void __attribute__((weak)) sound_hal_stop(void) {}
