// Headless, synthetic LVGL test: no firmware main, network or device access.
#ifdef NDEBUG
#error "Native tests require active assertions; compile with -UNDEBUG."
#endif
#include "../src/settings_ui.h"
#include "../src/settings.h"
#include "../src/brightness.h"
#include "../src/splash.h"
#include "../src/idle.h"
#include "../src/night_clock.h"
#include "../src/notifications.h"
#include "../src/draw_buffers.h"
#include "../src/hal/board_caps.h"
#include "settings_stubs/Preferences.h"
#include <lvgl.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

uint32_t fake_ms = 0;
static bool audio = false;
static time_t epoch = 1796684340;
time_t night_clock_epoch() { return epoch; }
static int rate_group = 0;
int usage_rate_group() { return rate_group; }
static BoardCaps caps = {"Synthetic preview", 480, 480, 2, false, true, true};
static std::vector<uint32_t> framebuffer;
static size_t draw_buffer_bytes = 0;
const BoardCaps& board_caps() { return caps; }
bool sound_hal_available() { return audio; }
bool claude_oauth_login_rejected() { return false; }
static int test_sounds = 0;
static Notice last_sound = Notice::None;
bool sound_hal_play_notice(Notice kind) { ++test_sounds; last_sound = kind; return true; }
SoundRequestResult sound_hal_request_notice(Notice kind) {
    return sound_hal_play_notice(kind) ? SoundRequestResult::Queued : SoundRequestResult::Busy;
}
void sound_hal_stop() {}
bool power_hal_can_shutdown() { return true; }
bool power_hal_is_vbus_in() { return true; }
void display_hal_set_brightness(uint8_t) {}

static void flush(lv_display_t* display, const lv_area_t* area, uint8_t* data) {
    const int width = area->x2 - area->x1 + 1;
    assert(area->x1 >= 0 && area->x2 < caps.width && area->y1 >= 0 && area->y2 < caps.height);
    const auto stride = lv_draw_buf_width_to_stride(width, LV_COLOR_FORMAT_RGB565);
    assert(stride * (area->y2 - area->y1 + 1) <= draw_buffer_bytes);
    for (int y = area->y1; y <= area->y2; ++y) {
        const auto* row = reinterpret_cast<const uint16_t*>(data + (y - area->y1) * stride);
        for (int x = 0; x < width; ++x) {
            const uint16_t pixel = row[x];
            const unsigned r = (pixel >> 11) & 31, g = (pixel >> 5) & 63, b = pixel & 31;
            framebuffer[y * caps.width + area->x1 + x] =
                (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
        }
    }
    lv_display_flush_ready(display);
}

static void round_area(lv_event_t* event) {
    auto* area = static_cast<lv_area_t*>(lv_event_get_param(event));
    area->x1 &= ~1; area->y1 &= ~1;
    area->x2 |= 1; area->y2 |= 1;
}

static lv_obj_t* find_label(lv_obj_t* parent, const char* text) {
    if (lv_obj_check_type(parent, &lv_label_class) &&
        strcmp(lv_label_get_text(parent), text) == 0) return parent;
    for (uint32_t i = 0; i < lv_obj_get_child_count(parent); ++i) {
        if (auto* result = find_label(lv_obj_get_child(parent, i), text)) return result;
    }
    return nullptr;
}

static void tap(const char* text) {
    auto* obj = find_label(lv_layer_top(), text);
    assert(obj);
    lv_obj_send_event(lv_obj_get_parent(obj), LV_EVENT_CLICKED, nullptr);
    lv_refr_now(nullptr);
}

static void shot(const char* directory, const char* name) {
    lv_refr_now(nullptr);
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s.ppm", directory, name);
    FILE* file = fopen(path, "wb");
    assert(file);
    fprintf(file, "P6\n%d %d\n255\n", caps.width, caps.height);
    for (uint32_t pixel : framebuffer) {
        const uint8_t rgb[] = {uint8_t(pixel >> 16), uint8_t(pixel >> 8), uint8_t(pixel)};
        const auto written = fwrite(rgb, 1, 3, file);
        assert(written == 3);
    }
    fclose(file);
}

static void row_bounds(std::initializer_list<const char*> names) {
    lv_refr_now(nullptr);
    for (const char* name : names) {
        auto* title = find_label(lv_layer_top(), name);
        assert(title);
        auto* row = lv_obj_get_parent(title);
        assert(lv_obj_get_child_count(row) == 2);
        auto* value = lv_obj_get_child(row, 1);
        lv_area_t a, b, r;
        lv_obj_get_coords(title, &a);
        lv_obj_get_coords(value, &b);
        lv_obj_get_coords(row, &r);
        assert(a.x1 >= 24 && b.x2 < caps.width - 24);
        assert(a.x2 + 8 < b.x1);  // labels may never collide, including compact
        assert(a.y1 >= r.y1 && a.y2 <= r.y2 && b.y1 >= r.y1 && b.y2 <= r.y2);
        assert(r.y2 < caps.height - 40);
    }
}

int main(int argc, char** argv) {
    assert(argc == 4 || (argc == 5 && strcmp(argv[4], "legacy-buffers") == 0));
    caps.width = atoi(argv[1]);
    caps.height = atoi(argv[2]);
    lv_init();
    lv_tick_set_cb([] { return fake_ms; });
    auto* display = lv_display_create(caps.width, caps.height);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    const bool legacy = argc == 5;
    const auto buffers = legacy ? draw_buffers::Plan{20, true, size_t(caps.width) * 20 * 2}
                                : draw_buffers::plan(caps.width, false);
    draw_buffer_bytes = buffers.bytes_per_buffer;
    assert(buffers.double_buffer == legacy);
    const size_t pixels = caps.width * buffers.lines;
    static constexpr uint16_t canary = 0xcafe;
    std::vector<uint16_t> draw_buffer(pixels + 32, canary);
    std::vector<uint16_t> second_buffer(legacy ? pixels + 32 : 0, canary);
    framebuffer.resize(caps.width * caps.height);
    lv_display_set_buffers(display, draw_buffer.data() + 16,
                           legacy ? second_buffer.data() + 16 : nullptr,
                           buffers.bytes_per_buffer, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    lv_display_add_event_cb(display, round_area, LV_EVENT_INVALIDATE_AREA, nullptr);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    settings_init();
    idle_init();
    brightness_init();
    splash_init(lv_screen_active());
    splash_show();
    const auto before = lv_obj_get_child_count(lv_layer_top());
    const auto writes_before = fake_preferences::writes;
    settings_ui_toggle();
    assert(settings_ui_is_open());
    assert(fake_preferences::writes == writes_before);  // opening is read-only
    row_bounds({"Display", "Animations", "Night mode", "Sounds", "Button guide"});
    shot(argv[3], "settings");

    tap("Sounds");  // unavailable audio cannot save or enable sound
    assert(!settings_get().sound && fake_preferences::writes == writes_before);
    tap("Display");
    tap("Brightness");
    assert(brightness_step() == 4);
    tap("Display sleep");
    assert(settings_get().timeout_index == 4);
    tap("Sleep on USB");
    assert(settings_get().sleep_on_usb);
    row_bounds({"Brightness", "Display sleep", "Sleep on USB"});
    shot(argv[3], "changed");

    fake_preferences::fail_write = true;
    tap("Display sleep");
    assert(settings_get().timeout_index == 4);
    assert(find_label(lv_layer_top(), "Could not save. Please try again."));
    shot(argv[3], "save-failure");
    fake_preferences::fail_write = false;
    tap("Back");
    tap("Button guide");
    assert(find_label(lv_layer_top(), "Clears saved WiFi! Not needed for sleep."));
    shot(argv[3], "buttons");
    tap("Back");
    tap("Animations");
    row_bounds({"Playback", "Pin this", "Favorite"});
    const auto before_browsing = fake_preferences::writes;
    const auto main_animation = splash_current_animation();
    tap("Next");
    assert(fake_preferences::writes == before_browsing && splash_current_animation() == main_animation);
    fake_ms += 1000;
    settings_ui_tick();
    shot(argv[3], "animations");
    tap("Pin this");
    assert(settings_get().animation == 1 && settings_get().animation_mode == AnimationMode::Pinned);
    assert(splash_current_animation() == 1);
    fake_ms += 21000;
    splash_tick();
    assert(splash_current_animation() == 1);  // timer cannot replace a pin
    rate_group = 3;
    splash_pick_for_current_rate();
    assert(splash_current_animation() == 1);  // nor can a usage-rate change
    rate_group = 0;
    settings_init();
    assert(settings_get().animation == 1 && settings_get().animation_mode == AnimationMode::Pinned);
    tap("Favorite");
    assert(settings_get().favorites == 3);
    tap("Playback");
    assert(settings_get().animation_mode == AnimationMode::Favorites);
    for (int i = 0; i < 20; ++i) { splash_next(); assert(splash_current_animation() <= 1); }
    tap("Favorite");  // remove animation 1, leaving the first favorite
    assert(settings_get().favorites == 1);
    tap("Prev");
    const auto before_last_favorite = fake_preferences::writes;
    tap("Favorite");
    assert(settings_get().favorites == 1 && fake_preferences::writes == before_last_favorite);
    assert(find_label(lv_layer_top(), "Keep at least one favorite."));
    shot(argv[3], "favorites");
    tap("Back");

    tap("Night mode");
    row_bounds({"Enabled", "Start", "End", "Timezone", "Local time"});
    shot(argv[3], "night-defaults");
    tap("Enabled");
    tap("Start");
    tap("End");
    tap("Timezone");
    assert(settings_get().night_enabled && settings_get().night_start == 1410 &&
           settings_get().night_end == 450 && settings_get().timezone == 1);
    settings_init();
    assert(settings_get().night_enabled && settings_get().night_start == 1410);
    shot(argv[3], "night-enabled");
    epoch = 1796687400;  // 23:50 UTC, inside the selected quiet window
    fake_ms += 1000; settings_ui_tick();
    assert(night_clock_now().active);
    shot(argv[3], "night-active");
    epoch = 0;
    fake_ms += 1000; settings_ui_tick();
    assert(find_label(lv_layer_top(), "Syncing") && !night_clock_now().active);
    shot(argv[3], "night-unsynced");
    tap("Enabled");
    tap("Back");
    tap("Done");
    assert(!settings_ui_is_open());
    assert(lv_obj_get_child_count(lv_layer_top()) == before);

    audio = true;
    settings_ui_toggle();
    shot(argv[3], "audio-home");
    tap("Sounds");
    row_bounds({"Enabled", "Test near full", "Test available", "Test login"});
    tap("Test near full");
    assert(test_sounds == 0 && find_label(lv_layer_top(), "Turn sounds on first."));
    tap("Enabled");
    assert(settings_get().sound);
    tap("Test near full");
    assert(test_sounds == 1 && last_sound == Notice::NearFull);
    tap("Test available");
    assert(test_sounds == 2 && last_sound == Notice::Available);
    tap("Test login");
    assert(test_sounds == 3 && last_sound == Notice::Login);
    shot(argv[3], "audio-supported");
    assert(settings_toggle_night());
    epoch = 1796687400;
    tap("Test login");
    assert(test_sounds == 3 && find_label(lv_layer_top(), "Night mode: sounds muted."));
    shot(argv[3], "audio-night-muted");
    assert(settings_toggle_night());
    settings_ui_close();
    for (int i = 0; i < 50; ++i) {
        settings_ui_toggle();
        tap("Animations");
        tap("Next");
        fake_ms += 200; settings_ui_tick();
        settings_ui_close();  // also deletes independent preview state
        settings_ui_tick();
    }
    assert(lv_obj_get_child_count(lv_layer_top()) == before);
    assert(settings_set_animation_mode(AnimationMode::Automatic, 0));
    splash_preferences_changed();
    const auto automatic_first = splash_current_animation();
    fake_ms += 21000; splash_tick();
    assert(splash_current_animation() != automatic_first);
    rate_group = 3;
    splash_pick_for_current_rate();
    assert(strstr(splash_animation_name(splash_current_animation()), "dj"));
    rate_group = 0;
    assert(settings_pin_animation(12));
    splash_preferences_changed();
    splash_next();
    assert(splash_current_animation() == 0 && settings_get().animation == 0);
    fake_preferences::fail_write = true;
    splash_next();
    assert(splash_current_animation() == 0 && settings_get().animation == 0);
    for (size_t i = 0; i < 16; ++i) {
        assert(draw_buffer[i] == canary && draw_buffer[pixels + 16 + i] == canary);
        if (legacy) assert(second_buffer[i] == canary && second_buffer[pixels + 16 + i] == canary);
    }
    puts(legacy ? "PASS: legacy two 20-line RGB565 buffers, full UI regression/canaries" :
         "PASS: real LVGL pages with single 10-line RGB565 strip/canaries, live preview/read-only browsing, pins/favorites, night/unsynced clock, failures, cleanup");
}
