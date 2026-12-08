#include "settings_ui.h"
#include "settings.h"
#include "brightness.h"
#include "splash.h"
#include "idle.h"
#include "night_clock.h"
#include "notifications.h"
#include <Arduino.h>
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
enum Row { BRIGHTNESS, SOUND, TIMEOUT, USB_SLEEP, GUIDE, DISPLAY_PAGE, ANIMATIONS,
           NIGHT, MODE, PIN, FAVORITE, NIGHT_ON, START, END, ZONE, LOCAL,
           PREV, NEXT, SOUND_ON, TEST_FULL, TEST_FREE, TEST_LOGIN, ROW_COUNT };
enum class Page { Home, Display, Guide, Animations, Night, Sounds };
lv_obj_t* root = nullptr;
lv_obj_t* values[ROW_COUNT] = {};
lv_obj_t* footer = nullptr;
Page page = Page::Home;
uint8_t browsing = 0;
lv_obj_t* animation_name = nullptr;
lv_obj_t* animation_counter = nullptr;
bool last_save_ok = true;
const char* message = nullptr;
bool message_error = true;

void build(Page next);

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
    if (page != Page::Home) build(Page::Home);
    else settings_ui_close();
}

void row_cb(lv_event_t* event) {
    const auto row = static_cast<Row>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    message = nullptr;
    message_error = true;
    bool ok = true;
    switch (row) {
    case BRIGHTNESS: ok = brightness_cycle(); break;
    case SOUND:
        if (!sound_hal_available()) {
            message = "Audio is not available.";
            settings_ui_refresh();
            return;
        }
        build(Page::Sounds); return;
    case SOUND_ON:
        ok = settings_toggle_sound();
        if (ok && !settings_get().sound) sound_hal_stop();
        break;
    case TEST_FULL:
    case TEST_FREE:
    case TEST_LOGIN: {
        const Notice notice = row == TEST_FULL ? Notice::NearFull : row == TEST_FREE ? Notice::Available : Notice::Login;
        const auto result = notifications_test(notice);
        message = notifications_test_message(result);
        message_error = result != SoundTestResult::Queued;
        settings_ui_refresh();
        return;
    }
    case TIMEOUT: ok = settings_cycle_timeout(); break;
    case USB_SLEEP: ok = settings_toggle_usb_sleep(); break;
    case GUIDE: build(Page::Guide); return;
    case DISPLAY_PAGE: build(Page::Display); return;
    case ANIMATIONS: browsing = settings_get().animation; build(Page::Animations); return;
    case NIGHT: build(Page::Night); return;
    case PREV:
    case NEXT:
        browsing = (browsing + (row == NEXT ? 1 : splash_animation_count() - 1)) % splash_animation_count();
        splash_preview_select(browsing);
        settings_ui_refresh();
        return;  // Browsing is preview-only: no NVS writes or main splash change.
    case MODE: {
        const auto next = AnimationMode((uint8_t(settings_get().animation_mode) + 1) % 3);
        if (next == AnimationMode::Favorites && !settings_get().favorites) {
            message = "Choose a favorite first.";
            settings_ui_refresh();
            return;
        }
        ok = settings_set_animation_mode(next, browsing);
        break;
    }
    case PIN: ok = settings_pin_animation(browsing); break;
    case FAVORITE:
        if (settings_get().animation_mode == AnimationMode::Favorites &&
            settings_get().favorites == (1U << browsing)) {
            message = "Keep at least one favorite.";
            settings_ui_refresh();
            return;
        }
        ok = settings_toggle_favorite(browsing);
        break;
    case NIGHT_ON: ok = settings_toggle_night(); break;
    case START: ok = settings_cycle_night_start(); break;
    case END: ok = settings_cycle_night_end(); break;
    case ZONE: ok = settings_cycle_timezone(); break;
    default: return;
    }
    if (ok) {
        idle_note_activity();  // Allow two-minute manual wake if night just enabled.
        if (page == Page::Animations) splash_preferences_changed();
    }
    settings_ui_refresh(ok);
}

lv_obj_t* button(lv_obj_t* parent, const char* text, int x, int y, int width, Row action) {
    auto* obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, 48);
    lv_obj_set_style_bg_color(obj, THEME_PANEL, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, 8, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(obj, row_cb, LV_EVENT_CLICKED, reinterpret_cast<void*>(uintptr_t(action)));
    lv_obj_center(label(obj, text, &font_styrene_16, THEME_TEXT));
    return obj;
}

void add_row(Row id, const char* text, int y, int height) {
    auto* row = button(root, "", 24, y, board_caps().width - 48, id);
    lv_obj_delete(lv_obj_get_child(row, 0));
    lv_obj_set_height(row, height);
    auto* name = label(row, text, row_font(), THEME_TEXT);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 14, 0);
    values[id] = label(row, "", &font_styrene_16, THEME_ACCENT);
    lv_obj_align(values[id], LV_ALIGN_RIGHT_MID, -14, 0);
    if ((id == SOUND && !sound_hal_available()) || id == LOCAL) {
        lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_color(name, THEME_DIM, 0);
        lv_obj_set_style_text_color(values[id], THEME_DIM, 0);
    }
}

void build(Page next) {
    splash_preview_destroy();
    if (root) lv_obj_delete(root);
    for (auto& value : values) value = nullptr;
    footer = nullptr;
    page = next;
    message = nullptr;
    animation_name = animation_counter = nullptr;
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

    const char* title_text = page == Page::Guide ? "Buttons" : page == Page::Display ? "Display"
        : page == Page::Animations ? "Animations" : page == Page::Night ? "Night mode"
        : page == Page::Sounds ? "Sounds" : "Settings";
    lv_obj_t* title = label(root, title_text, &font_tiempos_34, THEME_TEXT);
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
    lv_obj_center(label(back, page != Page::Home ? "Back" : "Done", &font_styrene_16, THEME_TEXT));

    if (page == Page::Home) {
        const Row ids[] = {DISPLAY_PAGE, ANIMATIONS, NIGHT, SOUND, GUIDE};
        const char* names[] = {"Display", "Animations", "Night mode", "Sounds", "Button guide"};
        for (int i = 0; i < 5; ++i) add_row(ids[i], names[i], top + i * (row_h + gap), row_h);
    } else if (page == Page::Display) {
        add_row(BRIGHTNESS, "Brightness", top, row_h);
        add_row(TIMEOUT, "Display sleep", top + row_h + gap, row_h);
        add_row(USB_SLEEP, "Sleep on USB", top + 2 * (row_h + gap), row_h);
    } else if (page == Page::Sounds) {
        const Row ids[] = {SOUND_ON, TEST_FULL, TEST_FREE, TEST_LOGIN};
        const char* names[] = {"Enabled", "Test near full", "Test available", "Test login"};
        for (int i = 0; i < 4; ++i) add_row(ids[i], names[i], top + i * (row_h + gap), row_h);
    } else if (page == Page::Night) {
        const Row ids[] = {NIGHT_ON, START, END, ZONE, LOCAL};
        const char* names[] = {"Enabled", "Start", "End", "Timezone", "Local time"};
        for (int i = 0; i < 5; ++i) add_row(ids[i], names[i], top + i * (row_h + gap), row_h);
    } else if (page == Page::Animations) {
        const int size = compact ? 120 : 140;
        auto* art = splash_preview_create(root, browsing, size);
        lv_obj_set_pos(art, (caps.width - size) / 2, top);
        button(root, "Prev", 24, top + size / 2 - 24, 64, PREV);
        button(root, "Next", caps.width - 88, top + size / 2 - 24, 64, NEXT);
        animation_name = label(root, "", row_font(), THEME_TEXT);
        lv_obj_set_width(animation_name, caps.width - 48);
        lv_obj_set_style_text_align(animation_name, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(animation_name, 24, top + size + 8);
        animation_counter = label(root, "", &font_styrene_14, THEME_DIM);
        lv_obj_set_pos(animation_counter, 24, top + size + 34);
        lv_obj_set_width(animation_counter, caps.width - 48);
        lv_obj_set_style_text_align(animation_counter, LV_TEXT_ALIGN_CENTER, 0);
        const int actions = compact ? 264 : 294;
        add_row(MODE, "Playback", actions, 44);
        add_row(PIN, "Pin this", actions + 50, 44);
        add_row(FAVORITE, "Favorite", actions + 100, 44);
    } else {
        const char* names[] = {"Touch", "PWR tap", "PWR hold 3s", "BOOT + PWR tap", "BOOT 3s + release"};
        const char* details[] = {
            "Tap: Claude / usage. Hold: settings.",
            "Animation / brightness; in menu: brightness.",
            power_hal_can_shutdown() ? "Shutdown; PWR again to start." : "Power-off is board-specific.",
            "Rotate on supported boards.",
            "Clears saved WiFi! Not needed for sleep."
        };
        for (int i = 0; i < 5; ++i) {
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
    else build(Page::Home);
}

void settings_ui_close(void) {
    splash_preview_destroy();
    if (root) lv_obj_delete(root);
    root = nullptr;
    footer = nullptr;
    for (auto& value : values) value = nullptr;
    page = Page::Home;
}

bool settings_ui_is_open(void) { return root != nullptr; }

void settings_ui_refresh(bool save_ok) {
    if (!root) return;
    last_save_ok = save_ok;
    if (page == Page::Guide) {
        lv_label_set_text(footer, board_caps().button_count > 1 ? "KEY: open / close settings" : "Hold display to open settings");
        return;
    }
    char buf[24];
    const auto& s = settings_get();
    const char* mode = s.animation_mode == AnimationMode::Automatic ? "Automatic"
        : s.animation_mode == AnimationMode::Pinned ? "Pinned" : "Favorites";
    const char* hint = "Changes save immediately.";
    if (page == Page::Home) {
        lv_label_set_text(values[DISPLAY_PAGE], ">");
        lv_label_set_text(values[ANIMATIONS], mode);
        lv_label_set_text(values[NIGHT], s.night_enabled ? "On" : "Off");
        lv_label_set_text(values[SOUND], !sound_hal_available() ? "Not available" : s.sound ? "On" : "Off");
        lv_label_set_text(values[GUIDE], ">");
    } else if (page == Page::Display) {
        snprintf(buf, sizeof(buf), "%u / %u", brightness_step(), brightness_step_count());
        lv_label_set_text(values[BRIGHTNESS], buf);
        const auto minutes = settings_state::TIMEOUT_MINUTES[s.timeout_index];
        snprintf(buf, sizeof(buf), "%u min", minutes);
        lv_label_set_text(values[TIMEOUT], minutes ? buf : "Never");
        lv_label_set_text(values[USB_SLEEP], s.sleep_on_usb ? "On" : "Off");
        hint = "Display sleep is not shutdown.";
    } else if (page == Page::Animations) {
        lv_label_set_text(animation_name, splash_animation_name(browsing));
        snprintf(buf, sizeof(buf), "%u / %u", browsing + 1, splash_animation_count());
        lv_label_set_text(animation_counter, buf);
        lv_label_set_text(values[MODE], mode);
        lv_label_set_text(values[PIN], s.animation_mode == AnimationMode::Pinned && s.animation == browsing ? "Pinned" : ">");
        lv_label_set_text(values[FAVORITE], s.favorites & (1U << browsing) ? "Yes" : "No");
        hint = "Browse first, then pin or favorite.";
    } else if (page == Page::Sounds) {
        lv_label_set_text(values[SOUND_ON], s.sound ? "On" : "Off");
        lv_label_set_text(values[TEST_FULL], ">");
        lv_label_set_text(values[TEST_FREE], ">");
        lv_label_set_text(values[TEST_LOGIN], ">");
        hint = "Tests respect mute and night mode.";
    } else if (page == Page::Night) {
        lv_label_set_text(values[NIGHT_ON], s.night_enabled ? "On" : "Off");
        snprintf(buf, sizeof(buf), "%02u:%02u", s.night_start / 60, s.night_start % 60);
        lv_label_set_text(values[START], buf);
        snprintf(buf, sizeof(buf), "%02u:%02u", s.night_end / 60, s.night_end % 60);
        lv_label_set_text(values[END], buf);
        lv_label_set_text(values[ZONE], night_timezone_name(s.timezone));
        const auto clock = night_clock_now();
        snprintf(buf, sizeof(buf), "%02u:%02u", clock.minute / 60, clock.minute % 60);
        lv_label_set_text(values[LOCAL], clock.synced ? buf : "Syncing");
        hint = !clock.synced ? "Waiting for time; night mode stays off."
            : clock.active ? "Quiet now; manual wake lasts 2 min." : "Display + sound only; WiFi stays on.";
    }
    lv_label_set_text(footer, !save_ok ? "Could not save. Please try again." : message ? message : hint);
    lv_obj_set_style_text_color(footer, !save_ok || (message && message_error) ? THEME_RED : THEME_DIM, 0);
}

void settings_ui_tick(void) {
    if (!root) return;
    if (page == Page::Animations) splash_preview_tick();
    static uint32_t refreshed = 0;
    if (page == Page::Night && millis() - refreshed >= 1000) {
        refreshed = millis();
        settings_ui_refresh(last_save_ok);
    }
}
