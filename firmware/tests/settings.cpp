#ifdef NDEBUG
#error "Native tests require active assertions; compile with -UNDEBUG."
#endif
#include "../src/settings.h"
#include "../src/menu_button.h"
#include "../src/brightness.h"
#include "../src/idle.h"
#include "../src/idle_cfg.h"
#include "../src/night_clock.h"
#include "../src/night_policy.h"
#include "../src/animation_policy.h"
#include "settings_stubs/Preferences.h"
#include <assert.h>
#include <stdio.h>
#include <initializer_list>

uint32_t fake_ms = 0;
static time_t fake_epoch = 0;
time_t night_clock_epoch() { return fake_epoch; }
static bool usb = true;
static uint8_t panel_brightness = 0;
void display_hal_set_brightness(uint8_t level) { panel_brightness = level; }
bool power_hal_is_vbus_in(void) { return usb; }

static void defaults() {
    const auto& s = settings_get();
    assert(!s.sound && !s.sleep_on_usb && s.timeout_index == 3);
    assert(!s.night_enabled && s.animation_mode == AnimationMode::Automatic);
}

static void encoding() {
    for (uint8_t i = 0; i < settings_state::TIMEOUT_COUNT; ++i) {
        for (bool sound : {false, true}) {
            for (bool sleep_usb : {false, true}) {
                const DeviceSettings s{sound, sleep_usb, i};
                const auto decoded = settings_state::decode(settings_state::encode(s));
                assert(decoded.sound == sound && decoded.sleep_on_usb == sleep_usb && decoded.timeout_index == i);
            }
        }
    }
    for (uint32_t invalid : {0U, 0xFFFFFFFFU, 0xC1020300U, 0xC1010500U,
                             0xC1010800U, 0xC1010004U, 0xC1018000U}) {
        const auto s = settings_state::decode(invalid);
        assert(!s.sound && !s.sleep_on_usb && s.timeout_index == 3);
    }
}

static void persistence() {
    settings_init();
    defaults();
    assert(fake_preferences::writes == 0);
    fake_preferences::can_read = false;
    settings_init();
    defaults();
    fake_preferences::can_read = true;

    assert(settings_toggle_sound());
    assert(settings_toggle_usb_sleep());
    assert(settings_cycle_timeout());
    assert(settings_get().sound && settings_get().sleep_on_usb && settings_get().timeout_index == 4);
    settings_init();
    assert(settings_get().sound && settings_get().sleep_on_usb && settings_get().timeout_index == 4);

    const auto before = settings_state::encode_v2(settings_get());
    fake_preferences::can_write = false;
    assert(!settings_toggle_sound() && !settings_toggle_usb_sleep() && !settings_cycle_timeout());
    assert(settings_state::encode_v2(settings_get()) == before);
    fake_preferences::can_write = true;
    fake_preferences::fail_write = true;
    assert(!settings_toggle_sound() && !settings_toggle_usb_sleep() && !settings_cycle_timeout());
    assert(settings_state::encode_v2(settings_get()) == before && fake_preferences::ui_cfg2 == before);
    assert(fake_preferences::ui_cfg == 0);  // legacy record untouched for downgrade
    fake_preferences::fail_write = false;
    assert(settings_cycle_timeout());  // 60 min -> Never -> 5 min
    assert(settings_get().timeout_index == 0);
    assert(settings_cycle_timeout());
    assert(settings_get().timeout_index == 1);
}

static void sleep_policy() {
    const DeviceSettings original;
    assert(!settings_state::should_sleep(original, 1800000, 0, true));
    assert(!settings_state::should_sleep(original, 1799999, 0, false));
    assert(settings_state::should_sleep(original, 1800000, 0, false));
    DeviceSettings usb_sleep{false, true, 1};
    assert(settings_state::should_sleep(usb_sleep, 300000, 0, true));
    assert(!settings_state::should_sleep(usb_sleep, 299999, 0, true));
    assert(!settings_state::should_sleep(usb_sleep, 300000, 1, true));
    usb_sleep.timeout_index = 0;
    assert(!settings_state::should_sleep(usb_sleep, UINT32_MAX, 0, true));
    assert(!settings_state::should_sleep(usb_sleep, UINT32_MAX, 0, false));
    usb_sleep.timeout_index = 1;
    const uint32_t start = UINT32_MAX - 1000;
    assert(settings_state::should_sleep(usb_sleep, start + 300000U, start, true));
}

static void brightness_and_idle() {
    fake_preferences::ui_cfg = 0;
    fake_preferences::ui_cfg2 = 0;
    fake_preferences::brt_idx = 0xFF;
    settings_init();
    idle_init();
    brightness_init();
    assert(brightness_step() == 3 && brightness_step_count() == 4 && panel_brightness == 200);
    assert(brightness_cycle());
    assert(brightness_step() == 4 && panel_brightness == 255);
    brightness_init();
    assert(brightness_step() == 4);
    fake_preferences::fail_write = true;
    assert(!brightness_cycle());
    assert(brightness_step() == 4 && panel_brightness == 255);
    fake_preferences::fail_write = false;
    fake_preferences::can_write = false;
    assert(!brightness_cycle());
    assert(brightness_step() == 4);
    fake_preferences::can_write = true;

    fake_ms = 60 * 60 * 1000U;
    idle_tick();  // Original USB behavior: stay awake.
    assert(!idle_is_asleep() && panel_brightness == 255);
    assert(settings_toggle_usb_sleep());
    fake_ms += 30 * 60 * 1000U;
    idle_tick();
    fake_ms += IDLE_FADE_OUT_MS;
    idle_tick();
    assert(idle_is_asleep() && panel_brightness == 0);
    assert(idle_consume_wake_press());  // First press wakes only.
    fake_ms += IDLE_FADE_IN_MS;
    idle_tick();
    assert(!idle_is_asleep() && panel_brightness == 255);
    assert(!idle_consume_wake_press());

    fake_ms += 30 * 60 * 1000U;
    idle_tick();
    fake_ms += IDLE_FADE_OUT_MS;
    idle_tick();
    assert(panel_brightness == 0);
    assert(settings_toggle_usb_sleep());
    idle_tick();  // Returning to USB-always-on wakes the display.
    fake_ms += IDLE_FADE_IN_MS;
    idle_tick();
    assert(!idle_is_asleep() && panel_brightness == 255);
}

static void modern_preferences() {
    DeviceSettings legacy{false, true, 1};
    fake_preferences::ui_cfg = settings_state::encode(legacy);
    fake_preferences::ui_cfg2 = 0;
    const int before = fake_preferences::writes;
    settings_init();
    assert(settings_get().sleep_on_usb && settings_get().timeout_index == 1);
    assert(!settings_get().night_enabled && fake_preferences::writes == before);
    assert(settings_toggle_night());
    assert(settings_pin_animation(12));
    assert(settings_toggle_favorite(12));
    settings_init();
    assert(settings_get().night_enabled && settings_get().animation == 12);
    assert(settings_get().animation_mode == AnimationMode::Pinned);
    assert(settings_get().favorites == (1 | (1 << 12)));
    assert(settings_get().sleep_on_usb && settings_get().timeout_index == 1);
    assert(!settings_pin_animation(13) && !settings_toggle_favorite(13));
    assert(!settings_set_animation_mode(AnimationMode(3), 0));
    fake_preferences::fail_write = true;
    const auto saved = settings_state::encode_v2(settings_get());
    assert(!settings_toggle_night() && !settings_cycle_night_start() &&
           !settings_cycle_night_end() && !settings_cycle_timezone() &&
           !settings_pin_animation(1) && !settings_toggle_favorite(1));
    assert(settings_state::encode_v2(settings_get()) == saved);
    fake_preferences::fail_write = false;

    for (uint8_t zone = 0; zone < 4; ++zone) {
        for (uint8_t index : {uint8_t(0), uint8_t(6), uint8_t(12)}) {
            DeviceSettings s = settings_get();
            s.timezone = zone;
            s.animation = index;
            for (auto mode : {AnimationMode::Automatic, AnimationMode::Pinned, AnimationMode::Favorites}) {
                s.animation_mode = mode;
                DeviceSettings decoded;
                const auto encoded = settings_state::encode_v2(s);
                assert(settings_state::decode_v2(encoded, decoded));
                assert(settings_state::encode_v2(decoded) == encoded);
                for (int bit = 49; bit < 64; ++bit) {
                    assert(!settings_state::decode_v2(encoded ^ (UINT64_C(1) << bit), decoded));
                }
            }
        }
    }
    DeviceSettings bad;
    for (int kind = 0; kind < 7; ++kind) {
        DeviceSettings s;
        if (kind == 0) s.timeout_index = 7;
        if (kind == 1) s.animation_mode = AnimationMode(3);
        if (kind == 2) s.animation = 15;
        if (kind == 3) s.night_start = 1440;
        if (kind == 4) s.night_end = 1440;
        if (kind == 5) s.night_start = s.night_end;
        if (kind == 6) { s.animation_mode = AnimationMode::Favorites; s.favorites = 0; }
        assert(!settings_state::decode_v2(settings_state::encode_v2(s), bad));
    }
    fake_preferences::ui_cfg2 = UINT64_MAX;  // bad V2 falls back to retained V1
    settings_init();
    assert(settings_get().sleep_on_usb && settings_get().timeout_index == 1);
    assert(!settings_get().night_enabled);

    DeviceSettings s;
    fake_preferences::ui_cfg2 = settings_state::encode_v2(s);
    settings_init();
    assert(settings_toggle_favorite(0));
    assert(!settings_get().favorites);
    const int before_empty = fake_preferences::writes;
    assert(!settings_set_animation_mode(AnimationMode::Favorites, 0));
    assert(settings_get().animation_mode == AnimationMode::Automatic && fake_preferences::writes == before_empty);
    s.animation_mode = AnimationMode::Favorites;
    fake_preferences::ui_cfg2 = settings_state::encode_v2(s);
    settings_init();
    assert(!settings_toggle_favorite(0));  // cannot empty an active favorites loop
    for (int i = 0; i < 48; ++i) {
        assert(settings_cycle_night_start() && settings_cycle_night_end());
        assert(settings_get().night_start != settings_get().night_end);
    }
}

static void favorites() {
    for (uint16_t mask = 1; mask <= settings_state::FAVORITES_MASK; ++mask) {
        for (uint8_t current = 0; current < settings_state::ANIMATION_COUNT; ++current) {
            const auto next = animation_policy::next_favorite(mask, current);
            assert(next < 13 && (mask & (1U << next)));
            for (int step = 1; step < 13; ++step) {
                const auto candidate = (current + step) % 13;
                if (candidate == next) break;
                assert(!(mask & (1U << candidate)));
            }
        }
    }
    assert(animation_policy::next_favorite(0, 12) == 0);
}

static void night_schedule() {
    DeviceSettings s;
    s.night_enabled = true;
    for (uint16_t minute = 0; minute < 1440; ++minute) {
        assert(night_policy::active(s, true, minute) == (minute >= 1380 || minute < 420));
        assert(!night_policy::active(s, false, minute));
    }
    s.night_start = 9 * 60; s.night_end = 17 * 60;
    for (uint16_t minute = 0; minute < 1440; ++minute) {
        assert(night_policy::active(s, true, minute) == (minute >= 540 && minute < 1020));
    }
    s.night_end = s.night_start;
    assert(!night_policy::active(s, true, 600));
    night_policy::ManualWake wake;
    assert(!wake.allowed(0));
    wake.activity(UINT32_MAX - 1000, true);
    assert(wake.allowed(1000));
    assert(!wake.allowed(119000));
    wake.reset();
    assert(!wake.allowed(0));
}

static void local_clock() {
    DeviceSettings s;
    s.night_enabled = true;
    fake_preferences::ui_cfg2 = settings_state::encode_v2(s);
    settings_init();
    fake_epoch = 0;
    assert(!night_clock_now().synced && !night_clock_now().active);
    fake_epoch = 1774745940;  // Berlin spring forward 01:59 -> 03:00
    assert(night_clock_now().minute == 119);
    fake_epoch = 1774746000;
    assert(night_clock_now().minute == 180);
    fake_epoch = 1792889940;  // Berlin fall back 02:59 -> 02:00
    assert(night_clock_now().minute == 179);
    fake_epoch = 1792890000;
    assert(night_clock_now().minute == 120);
    fake_epoch = 1782907200;  // July 1 12:00 UTC
    for (uint8_t zone = 0; zone < 4; ++zone) {
        s.timezone = zone;
        fake_preferences::ui_cfg2 = settings_state::encode_v2(s);
        settings_init();
        const uint16_t expected[] = {840, 720, 780, 480};
        assert(night_clock_now().minute == expected[zone]);
    }
}

static void night_idle() {
    DeviceSettings s;
    s.night_enabled = true;
    s.timeout_index = 0;  // Never + USB-always-on must not defeat night mode.
    s.timezone = 1;
    fake_preferences::ui_cfg2 = settings_state::encode_v2(s);
    settings_init();
    fake_ms = 0; fake_epoch = 1796684340;  // UTC 22:59
    idle_init(); idle_tick();
    assert(!idle_is_asleep());
    fake_epoch = 1796684400;  // 23:00 inclusive start
    idle_tick();
    fake_ms += IDLE_FADE_OUT_MS; idle_tick();
    assert(idle_is_asleep() && panel_brightness == 0);
    assert(idle_consume_wake_press());
    fake_ms += IDLE_FADE_IN_MS; idle_tick();
    assert(!idle_is_asleep() && panel_brightness > 0);
    fake_ms += 120000; idle_tick();
    fake_ms += IDLE_FADE_OUT_MS; idle_tick();
    assert(idle_is_asleep() && panel_brightness == 0);
    fake_epoch = 1796713200;  // 07:00 exclusive end: automatic morning wake
    idle_tick();
    fake_ms += IDLE_FADE_IN_MS; idle_tick();
    assert(!idle_is_asleep() && panel_brightness > 0);
    fake_epoch = 0;
}

static void menu_button() {
    MenuButton key;
    assert(!key.update(0, true, false));
    assert(!key.update(29, true, false));
    assert(key.update(30, true, false));
    assert(!key.update(10000, true, false));
    assert(!key.update(10010, false, false));
    assert(!key.update(10020, true, false));  // release bounce must not repeat
    assert(!key.update(10100, true, false));
    assert(!key.update(10200, false, false));
    assert(!key.update(10230, false, false));
    assert(!key.update(10300, true, true));  // BOOT/PWR chord
    assert(!key.update(10330, true, false));
    assert(!key.update(14000, true, false));
    assert(!key.update(14100, false, false));
    assert(!key.update(14130, false, false));
    assert(!key.update(14200, true, false));
    assert(!key.update(14210, true, true));  // chord joining during debounce
    assert(!key.update(14240, true, false));
    assert(!key.update(14300, false, false));
    assert(!key.update(14330, false, false));
    assert(!key.update(UINT32_MAX - 10, true, false));
    assert(key.update(20, true, false));
}

int main() {
    encoding();
    persistence();
    sleep_policy();
    brightness_and_idle();
    menu_button();
    modern_preferences();
    favorites();
    night_schedule();
    local_clock();
    night_idle();
    puts("PASS: settings/migration/failures, favorites, USB sleep, KEY, night schedule/manual wake/morning, timezones/DST");
}
