#include "../../hal/power_hal.h"
#include "board.h"
#include <Arduino.h>
#include <Wire.h>
#include <XPowersLib.h>

// AXP2101 PMU — identical chip and protocol to the S3 variant.

#define BATTERY_POLL_MS  2000
#define CHARGING_POLL_MS 500
#define PWR_POLL_MS      50

// The PMU instance is owned by board_init.cpp on this board — it has to
// come up before display_hal_init() to enable the LCD power rails. We
// reuse the same handle here for battery polling and PKEY IRQ wiring.
extern XPowersPMU board_pmu;
#define pmu board_pmu

static int      cached_pct        = -1;
static bool     cached_charging   = false;
static bool     cached_vbus       = false;
static bool     pwr_pressed_flag  = false;
static bool     pwr_down_flag     = false;
static bool     pwr_held          = false;
static bool     pwr_long_flag     = false;
static bool     pwr_released_flag = false;
static uint32_t last_battery_ms   = 0;
static uint32_t last_charging_ms  = 0;
static uint32_t last_pwr_ms       = 0;

void power_hal_init(void) {
    // pmu.begin() already ran in board_init(); just configure battery +
    // IRQ wiring here.
    pmu.enableBattDetection();
    pmu.enableBattVoltageMeasure();

    // Mirror the Waveshare XiaoZhi BSP charging config so the on-chip
    // fuel gauge has the right reference numbers. Without these,
    // getBatteryPercent() returns -1 / shows "---" on the UI.

    pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    pmu.clearIrqStatus();
    pmu.enableIRQ(XPOWERS_AXP2101_PKEY_SHORT_IRQ
                | XPOWERS_AXP2101_PKEY_NEGATIVE_IRQ
                | XPOWERS_AXP2101_PKEY_LONG_IRQ
                | XPOWERS_AXP2101_PKEY_POSITIVE_IRQ);

    // Keep the PMU's independent 8s hardware fallback. The shared gesture
    // policy handles the normal 3s PWR-only shutdown and excludes chords.
    pmu.setPowerKeyPressOffTime(XPOWERS_POWEROFF_8S);

    cached_charging = pmu.isCharging();
    cached_vbus     = pmu.isVbusIn();
    cached_pct = pmu.getBatteryPercent();
}

void power_hal_tick(void) {
    uint32_t now = millis(); 

    if (now - last_charging_ms >= CHARGING_POLL_MS) {
        last_charging_ms = now;
        cached_charging = pmu.isCharging();
        cached_vbus     = pmu.isVbusIn();
    }
    if (now - last_battery_ms >= BATTERY_POLL_MS) {
        last_battery_ms = now;
        cached_pct = pmu.getBatteryPercent();
    }
    if (now - last_pwr_ms >= PWR_POLL_MS) {
        last_pwr_ms = now;
        pmu.getIrqStatus();
        if (pmu.isPekeyNegativeIrq()) {
            pwr_down_flag = true;
            pwr_held = true;
        }
        if (pmu.isPekeyShortPressIrq())    pwr_pressed_flag  = true;
        if (pmu.isPekeyLongPressIrq())     pwr_long_flag     = true;
        if (pmu.isPekeyPositiveIrq()) {
            pwr_released_flag = true;
            pwr_held = false;
        }
        pmu.clearIrqStatus();
    }
}

int  power_hal_battery_pct(void) { return cached_pct; }
bool power_hal_is_charging(void) { return cached_charging; }
bool power_hal_is_vbus_in(void)  { return cached_vbus; }

bool power_hal_pwr_pressed(void) {
    if (pwr_pressed_flag) { pwr_pressed_flag = false; return true; }
    return false;
}

bool power_hal_pwr_is_held(void) { return pwr_held; }

bool power_hal_can_shutdown(void) { return true; }

void power_hal_shutdown(void) {
    // Request actual power-rail shutdown. Do not erase preferences, change
    // wake sources, or pretend success by blanking the screen/deep-sleeping.
    pmu.shutdown();
    delay(250);  // If CPU power remains on, return so main can report failure.
}

bool power_hal_pwr_down(void) {
    bool down = pwr_down_flag;
    pwr_down_flag = false;
    return down;
}

bool power_hal_pwr_long_pressed(void) {
    if (pwr_long_flag) { pwr_long_flag = false; return true; }
    return false;
}

bool power_hal_pwr_released(void) {
    if (pwr_released_flag) { pwr_released_flag = false; return true; }
    return false;
}
