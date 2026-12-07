#pragma once

// Power / battery / power-button abstraction. Replaces the legacy power.h
// API but keeps the same shape so existing call sites stay clean.
//
// Some boards (AMOLED-2.16) wire PWR through the PMU's PKEY IRQ; others
// (AMOLED-1.8) route it through an IO expander. The HAL hides which
// source produced the press — shared code just polls
// power_hal_pwr_pressed() once per loop.

void power_hal_init(void);
void power_hal_tick(void);

int  power_hal_battery_pct(void);  // 0..100, or -1 if no battery (see BoardCaps.has_battery)
bool power_hal_is_charging(void);
bool power_hal_is_vbus_in(void);   // USB cable present (true even without a battery)

// Edge-triggered: returns true once per PWR short-press, then clears.
bool power_hal_pwr_pressed(void);

// Optional physical level and press-down edge for safe button chords. Boards
// implementing these must retain the edge even if a complete tap occurs
// between polls. Default implementations report false.
bool power_hal_pwr_is_held(void);
bool power_hal_pwr_down(void);

// Optional real PMU shutdown, not display blanking or MCU deep sleep.
// Default: unsupported. A successful shutdown removes CPU power and never
// returns; callers must treat a return as failure and keep the UI usable.
bool power_hal_can_shutdown(void);
void power_hal_shutdown(void);

// Edge-triggered: true once when a PWR hold crosses the long-press threshold
// (~1.5s), then clears. This is NOT the software's 3s shutdown timer.
bool power_hal_pwr_long_pressed(void);

// Edge-triggered: true once on the PWR release edge, then clears. Completes
// a physical button hold.
bool power_hal_pwr_released(void);
