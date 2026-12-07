#ifdef NDEBUG
#error "Native tests require active assertions; compile with -UNDEBUG."
#endif
#include "../src/settings.h"
#include "../src/menu_button.h"
#include "../src/brightness.h"
#include "../src/idle.h"
#include "../src/idle_cfg.h"
#include "settings_stubs/Preferences.h"
#include <assert.h>
#include <stdio.h>
#include <initializer_list>

uint32_t fake_ms = 0;
static bool usb = true;
static uint8_t panel_brightness = 0;
void display_hal_set_brightness(uint8_t level) { panel_brightness = level; }
bool power_hal_is_vbus_in(void) { return usb; }

static void defaults() {
    const auto& s = settings_get();
    assert(!s.sound && !s.sleep_on_usb && s.timeout_index == 3);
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

    const auto before = settings_state::encode(settings_get());
    fake_preferences::can_write = false;
    assert(!settings_toggle_sound() && !settings_toggle_usb_sleep() && !settings_cycle_timeout());
    assert(settings_state::encode(settings_get()) == before);
    fake_preferences::can_write = true;
    fake_preferences::fail_write = true;
    assert(!settings_toggle_sound() && !settings_toggle_usb_sleep() && !settings_cycle_timeout());
    assert(settings_state::encode(settings_get()) == before && fake_preferences::ui_cfg == before);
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
    puts("PASS: local settings, invalid data, save failures, brightness, USB sleep/wake, KEY debounce/chords/wraparound");
}
