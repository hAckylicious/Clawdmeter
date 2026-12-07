#include "settings_ui.h"
#include "settings.h"
#include "brightness.h"
#include "theme.h"
#include "hal/board_caps.h"
#include "hal/power_hal.h"
#include "hal/sound_hal.h"
#include <lvgl.h>
#include <stdio.h>

LV_FONT_DECLARE(font_tiempos_34);
LV_FONT_DECLARE(font_styrene_20);
LV_FONT_DECLARE(font_styrene_16);
LV_FONT_DECLARE(font_styrene_14);

namespace {
enum Row { BRIGHTNESS, SOUND, TIMEOUT, USB_SLEEP, GUIDE, ROW_COUNT };
lv_obj_t* root = nullptr;
lv_obj_t* values[ROW_COUNT] = {};
lv_obj_t* footer = nullptr;
bool guide_open = false;

void build(bool guide);

const lv_font_t* row_font() {
    return board_caps().height >= 460 ? &font_styrene_20 : &font_styrene_16;
}

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font,
                lv_color_t color) {
    lv_obj_t* obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, color, 0);
    return obj;
}

void back_cb(lv_event_t*) {
    if (guide_open) build(false);
    else settings_ui_close();
}

void row_cb(lv_event_t* event) {
    const auto row = static_cast<Row>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    bool ok = true;
    switch (row) {
    case BRIGHTNESS: ok = brightness_cycle(); break;
    case SOUND:
        if (!sound_hal_available()) return;
        ok = settings_toggle_sound();
        break;
    case TIMEOUT: ok = settings_cycle_timeout(); break;
    case USB_SLEEP: ok = settings_toggle_usb_sleep(); break;
    case GUIDE: build(true); return;
    default: return;
    }
    settings_ui_refresh(ok);
}

void build(bool guide) {
    if (root) lv_obj_delete(root);
    for (auto& value : values) value = nullptr;
    footer = nullptr;
    guide_open = guide;
    const auto& caps = board_caps();
    const bool compact = caps.height < 460;
    const int top = compact ? 84 : 96;
    const int row_h = compact ? 54 : 60;
    const int gap = compact ? 7 : 8;

    root = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(root);
    lv_obj_set_pos(root, 0, 0);
    lv_obj_set_size(root, caps.width, caps.height);
    lv_obj_set_style_bg_color(root, THEME_BG, 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* title = label(root, guide ? "Buttons" : "Settings", &font_tiempos_34, THEME_TEXT);
    lv_obj_set_pos(title, 24, 28);

    lv_obj_t* back = lv_obj_create(root);
    lv_obj_remove_style_all(back);
    lv_obj_set_size(back, 88, 44);
    lv_obj_set_pos(back, caps.width - 112, 24);
    lv_obj_set_style_bg_color(back, THEME_PANEL, 0);
    lv_obj_set_style_bg_opa(back, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(back, 8, 0);
    lv_obj_add_flag(back, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(back, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_center(label(back, guide ? "Back" : "Done", &font_styrene_16, THEME_TEXT));

    if (!guide) {
        const char* names[] = {"Brightness", "Reset sound", "Display sleep", "Sleep on USB", "Button guide"};
        for (int i = 0; i < ROW_COUNT; ++i) {
            lv_obj_t* row = lv_obj_create(root);
            lv_obj_remove_style_all(row);
            lv_obj_set_pos(row, 24, top + i * (row_h + gap));
            lv_obj_set_size(row, caps.width - 48, row_h);
            lv_obj_set_style_bg_color(row, THEME_PANEL, 0);
            lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(row, 8, 0);
            lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(row, row_cb, LV_EVENT_CLICKED,
                                reinterpret_cast<void*>(static_cast<uintptr_t>(i)));
            lv_obj_t* name = label(row, names[i], row_font(), THEME_TEXT);
            lv_obj_align(name, LV_ALIGN_LEFT_MID, 14, 0);
            values[i] = label(row, "", &font_styrene_16, THEME_ACCENT);
            lv_obj_align(values[i], LV_ALIGN_RIGHT_MID, -14, 0);
            if (i == SOUND && !sound_hal_available()) {
                lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);
                lv_obj_set_style_text_color(name, THEME_DIM, 0);
                lv_obj_set_style_text_color(values[i], THEME_DIM, 0);
            }
        }
    } else {
        const char* names[] = {"Touch", "PWR tap", "PWR hold 3s", "BOOT + PWR tap", "BOOT 3s + release"};
        const char* details[] = {
            "Tap: Claude / usage. Hold: settings.",
            "Animation / brightness; in menu: brightness.",
            power_hal_can_shutdown() ? "Shutdown; PWR again to start." : "Power-off is board-specific.",
            "Rotate on supported boards.",
            "Clears saved WiFi! Not needed for sleep."
        };
        for (int i = 0; i < ROW_COUNT; ++i) {
            lv_obj_t* name = label(root, names[i], row_font(), i == GUIDE ? THEME_AMBER : THEME_TEXT);
            lv_obj_set_pos(name, 24, top + i * (row_h + gap));
            lv_obj_t* detail = label(root, details[i], compact ? &font_styrene_14 : &font_styrene_16, THEME_DIM);
            lv_obj_set_width(detail, caps.width - 48);
            lv_label_set_long_mode(detail, LV_LABEL_LONG_WRAP);
            lv_obj_set_pos(detail, 24, top + i * (row_h + gap) + 27);
        }
    }
    footer = label(root, "", compact ? &font_styrene_14 : &font_styrene_16, THEME_DIM);
    lv_obj_set_width(footer, caps.width - 48);
    lv_obj_set_style_text_align(footer, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, -16);
    settings_ui_refresh();
}
}  // namespace

void settings_ui_toggle(void) {
    if (root) settings_ui_close();
    else build(false);
}

void settings_ui_close(void) {
    if (root) lv_obj_delete(root);
    root = nullptr;
    footer = nullptr;
    for (auto& value : values) value = nullptr;
    guide_open = false;
}

bool settings_ui_is_open(void) { return root != nullptr; }

void settings_ui_refresh(bool save_ok) {
    if (!root) return;
    if (guide_open) {
        lv_label_set_text(footer, board_caps().button_count > 1 ? "KEY: open / close settings" : "Hold display to open settings");
        return;
    }
    char buf[24];
    snprintf(buf, sizeof(buf), "%u / %u", brightness_step(), brightness_step_count());
    lv_label_set_text(values[BRIGHTNESS], buf);
    lv_label_set_text(values[SOUND], !sound_hal_available() ? "Not available" : settings_get().sound ? "On" : "Off");
    const auto minutes = settings_state::TIMEOUT_MINUTES[settings_get().timeout_index];
    snprintf(buf, sizeof(buf), "%u min", minutes);
    lv_label_set_text(values[TIMEOUT], minutes ? buf : "Never");
    lv_label_set_text(values[USB_SLEEP], settings_get().sleep_on_usb ? "On" : "Off");
    lv_label_set_text(values[GUIDE], ">");
    lv_label_set_text(footer, save_ok ? "Display sleep is not shutdown." : "Could not save. Please try again.");
    lv_obj_set_style_text_color(footer, save_ok ? THEME_DIM : THEME_RED, 0);
}
