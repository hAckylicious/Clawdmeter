// Headless, synthetic LVGL test: no firmware main, network or device access.
#ifdef NDEBUG
#error "Native tests require active assertions; compile with -UNDEBUG."
#endif
#include "../src/settings_ui.h"
#include "../src/settings.h"
#include "../src/brightness.h"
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
static BoardCaps caps = {"Synthetic preview", 480, 480, 2, false, true, true};
static std::vector<uint32_t> framebuffer;
const BoardCaps& board_caps() { return caps; }
bool sound_hal_available() { return audio; }
bool power_hal_can_shutdown() { return true; }
bool power_hal_is_vbus_in() { return true; }
void display_hal_set_brightness(uint8_t) {}

static void flush(lv_display_t* display, const lv_area_t* area, uint8_t* data) {
    const int width = area->x2 - area->x1 + 1;
    for (int y = area->y1; y <= area->y2; ++y) {
        memcpy(framebuffer.data() + y * caps.width + area->x1,
               data + (y - area->y1) * width * 4, width * 4);
    }
    lv_display_flush_ready(display);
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

static void row_bounds() {
    lv_refr_now(nullptr);
    for (const char* name : {"Brightness", "Reset sound", "Display sleep", "Sleep on USB", "Button guide"}) {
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
    assert(argc == 4);
    caps.width = atoi(argv[1]);
    caps.height = atoi(argv[2]);
    lv_init();
    lv_tick_set_cb([] { return fake_ms; });
    auto* display = lv_display_create(caps.width, caps.height);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_XRGB8888);
    std::vector<uint32_t> draw_buffer(caps.width * 20);
    framebuffer.resize(caps.width * caps.height);
    lv_display_set_buffers(display, draw_buffer.data(), nullptr,
                           draw_buffer.size() * sizeof(uint32_t), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    settings_init();
    brightness_init();
    const auto before = lv_obj_get_child_count(lv_layer_top());
    const auto writes_before = fake_preferences::writes;
    settings_ui_toggle();
    assert(settings_ui_is_open());
    assert(fake_preferences::writes == writes_before);  // opening is read-only
    row_bounds();
    shot(argv[3], "settings");

    tap("Reset sound");  // unavailable audio cannot save or enable sound
    assert(!settings_get().sound && fake_preferences::writes == writes_before);
    tap("Brightness");
    assert(brightness_step() == 4);
    tap("Display sleep");
    assert(settings_get().timeout_index == 4);
    tap("Sleep on USB");
    assert(settings_get().sleep_on_usb);
    row_bounds();
    shot(argv[3], "changed");

    fake_preferences::fail_write = true;
    tap("Display sleep");
    assert(settings_get().timeout_index == 4);
    assert(find_label(lv_layer_top(), "Could not save. Please try again."));
    shot(argv[3], "save-failure");
    fake_preferences::fail_write = false;
    tap("Button guide");
    assert(find_label(lv_layer_top(), "Clears saved WiFi! Not needed for sleep."));
    shot(argv[3], "buttons");
    tap("Back");
    row_bounds();
    tap("Done");
    assert(!settings_ui_is_open());
    assert(lv_obj_get_child_count(lv_layer_top()) == before);

    audio = true;
    settings_ui_toggle();
    tap("Reset sound");
    assert(settings_get().sound);
    shot(argv[3], "audio-supported");
    settings_ui_close();
    for (int i = 0; i < 50; ++i) { settings_ui_toggle(); settings_ui_close(); }
    assert(lv_obj_get_child_count(lv_layer_top()) == before);
    puts("PASS: real LVGL menu actions/bounds, disabled audio, save failure, guide, repeated open/close");
}
