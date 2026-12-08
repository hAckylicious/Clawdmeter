#include "notifications.h"
#include "notification_policy.h"
#include "settings.h"
#include "night_clock.h"
#include "login_state.h"
#include "hal/sound_hal.h"
#include <Arduino.h>

static notification_policy::Budget budget;
static notification_policy::Login login;
static bool boot_consumed = false;  // Lifetime guard; account changes never reset it.

static bool quiet_now() {
    const auto clock = night_clock_now();
    return clock.active || (settings_get().night_enabled && !clock.synced);
}

void notifications_init(void) {
    budget = {};
    login = {};
    sound_hal_stop();
}

SoundTestResult notifications_test(Notice kind) {
    if (!settings_get().sound) return SoundTestResult::Disabled;
    if (quiet_now()) return SoundTestResult::Quiet;
    if (!sound_hal_available()) return SoundTestResult::Unavailable;
    switch (sound_hal_request_notice(kind)) {
    case SoundRequestResult::Queued: return SoundTestResult::Queued;
    case SoundRequestResult::Unavailable: return SoundTestResult::Unavailable;
    case SoundRequestResult::LowMemory: return SoundTestResult::LowMemory;
    case SoundRequestResult::Invalid: return SoundTestResult::Invalid;
    default: return SoundTestResult::Busy;
    }
}

const char* notifications_test_message(SoundTestResult result) {
    switch (result) {
    case SoundTestResult::Queued: return "Test sound requested.";
    case SoundTestResult::Disabled: return "Turn sounds on first.";
    case SoundTestResult::Quiet: return "Night mode: sounds muted.";
    case SoundTestResult::Unavailable: return "Audio is not available.";
    case SoundTestResult::LowMemory: return "Not enough free memory for audio.";
    case SoundTestResult::Invalid: return "Unknown test sound.";
    default: return "Audio busy; try again.";
    }
}

void notifications_boot_once(void) {
    if (boot_consumed) return;
    boot_consumed = true;
    (void)notifications_test(Notice::Boot);  // same opt-in/night/availability gates
}

void notifications_on_usage(const UsageLimits& limits) {
    const auto notice = budget.update(limits, millis());
    if (notice != Notice::None) (void)notifications_test(notice);
    // State advances even when muted/busy: never play an old event later.
}

void notifications_tick(void) {
    const auto notice = login.update(claude_oauth_login_rejected(), millis());
    if (notice != Notice::None) (void)notifications_test(notice);
    if (!settings_get().sound || quiet_now()) sound_hal_stop();
}
