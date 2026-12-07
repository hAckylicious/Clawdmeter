#include "display_hal.h"
#include "power_hal.h"

bool __attribute__((weak)) display_hal_rotate_ccw(void) { return false; }
bool __attribute__((weak)) power_hal_pwr_is_held(void) { return false; }
bool __attribute__((weak)) power_hal_pwr_down(void) { return false; }
bool __attribute__((weak)) power_hal_can_shutdown(void) { return false; }
void __attribute__((weak)) power_hal_shutdown(void) {}
