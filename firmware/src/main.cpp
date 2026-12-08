#include <Arduino.h>
#include <Wire.h>
#include <lvgl.h>
#include <esp_heap_caps.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "data.h"
#include "ui.h"
#include "net.h"
#include "claude_poll.h"
#include "wifi_creds.h"
#include "splash.h"
#include "idle.h"
#include "idle_cfg.h"
#include "brightness.h"
#include "button_gestures.h"
#include "menu_button.h"
#include "settings.h"
#include "settings_ui.h"
#include "notifications.h"
#include "draw_buffers.h"

#include "hal/board_caps.h"
#include "hal/display_hal.h"
#include "hal/touch_hal.h"
#include "hal/input_hal.h"
#include "hal/power_hal.h"
#include "hal/imu_hal.h"
#include "hal/sound_hal.h"

// ---- LVGL draw buffers (partial render mode) ----
// PSRAM ports retain two 40-line strips. Internal-RAM ports use one 10-line
// strip (9,600 bytes at 480 px, down from 38,400). my_flush_cb is synchronous,
// so there is no asynchronous display transfer to overlap with a second buffer.
#ifdef BOARD_HAS_PSRAM
static constexpr bool LV_HAS_PSRAM = true;
#define LV_BUF_CAPS (MALLOC_CAP_SPIRAM)
#else
static constexpr bool LV_HAS_PSRAM = false;
#define LV_BUF_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
#endif
static uint16_t* buf1 = nullptr;
static uint16_t* buf2 = nullptr;

static uint32_t my_tick(void) { return millis(); }

static void my_flush_cb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
    int32_t w = area->x2 - area->x1 + 1;
    int32_t h = area->y2 - area->y1 + 1;
    display_hal_draw_bitmap(area->x1, area->y1, w, h, (uint16_t*)px_map);
    lv_display_flush_ready(disp);
}

static void rounder_cb(lv_event_t* e) {
    lv_area_t* area = (lv_area_t*)lv_event_get_param(e);
    display_hal_round_area(&area->x1, &area->y1, &area->x2, &area->y2);
}

// Touch policy is driven by IDLE_WAKE_ON_TOUCH:
//   true  → a press edge while asleep wakes the device and the first touch is
//           swallowed (mirrors the button wake-consumption); a press while
//           awake counts as activity.
//   false → touch never counts as activity and is fully swallowed while the
//           panel is dark, so pets/sleeves can't wake it overnight and LVGL
//           can't quietly toggle splash<->usage on a black panel.
static void my_touch_cb(lv_indev_t* indev, lv_indev_data_t* data) {
    uint16_t x, y;
    bool pressed;
    touch_hal_read(&x, &y, &pressed);
    const bool raw_pressed = pressed;

    if (IDLE_WAKE_ON_TOUCH) {
        static bool touch_was = false;
        static bool touch_wake_swallowed = false;
        if (raw_pressed && !touch_was) {
            // Press edge — consume as wake if asleep.
            if (idle_consume_wake_press()) {
                touch_wake_swallowed = true;
                pressed = false;
            }
        } else if (!raw_pressed && touch_was) {
            // Release edge.
            if (touch_wake_swallowed) {
                touch_wake_swallowed = false;
                pressed = false;
            }
        } else if (raw_pressed && touch_wake_swallowed) {
            // Held finger through wake — keep hiding until release.
            pressed = false;
        }
        touch_was = raw_pressed;
    } else if (idle_is_asleep()) {
        pressed = false;
    }

    if (pressed) {
        data->point.x = x;
        data->point.y = y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

// ---- Serial command buffer ----
#define CMD_BUF_SIZE 64
static char cmd_buf[CMD_BUF_SIZE];
static int cmd_pos = 0;

static void send_screenshot() {
#ifndef BOARD_HAS_PSRAM
    // A full RGB565 framebuffer doesn't fit in internal SRAM on PSRAM-free
    // boards (e.g. 480×480×2 = 460 KB). Capture is unsupported there.
    Serial.println("SCREENSHOT_UNSUPPORTED");
    return;
#else
    const uint32_t w = board_caps().width;
    const uint32_t h = board_caps().height;
    const uint32_t row_bytes = w * 2;
    const uint32_t buf_size = row_bytes * h;
    uint8_t* sbuf = (uint8_t*)heap_caps_malloc(buf_size, MALLOC_CAP_SPIRAM);
    if (!sbuf) {
        Serial.println("SCREENSHOT_ERR");
        return;
    }

    lv_draw_buf_t draw_buf;
    lv_draw_buf_init(&draw_buf, w, h, LV_COLOR_FORMAT_RGB565, row_bytes, sbuf, buf_size);

    lv_result_t res = lv_snapshot_take_to_draw_buf(lv_screen_active(), LV_COLOR_FORMAT_RGB565, &draw_buf);
    if (res != LV_RESULT_OK) {
        heap_caps_free(sbuf);
        Serial.println("SCREENSHOT_ERR");
        return;
    }

    Serial.printf("SCREENSHOT_START %lu %lu %lu\n",
        (unsigned long)w, (unsigned long)h, (unsigned long)buf_size);
    Serial.flush();
    Serial.write(sbuf, buf_size);
    Serial.flush();
    Serial.println();
    Serial.println("SCREENSHOT_END");
    heap_caps_free(sbuf);
#endif
}

// Read-only connectivity check: never sends credentials or requests tokens.
static void check_network_connection() {
    Serial.printf("netdiag: WiFi=%d, heap=%u, largest=%u\n", (int)WiFi.status(),
                  ESP.getFreeHeap(),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    IPAddress ip;
    const char* host = "console.anthropic.com";
    if (!WiFi.hostByName(host, ip)) {
        Serial.println("netdiag: DNS lookup failed");
        return;
    }
    Serial.println("netdiag: DNS lookup OK");
    WiFiClientSecure client;
    client.setInsecure();  // Match the current HTTPS helper's TLS configuration.
    bool ok = client.connect(host, 443);
    char error[160] = {};
    int code = ok ? 0 : client.lastError(error, sizeof(error));
    Serial.printf("netdiag: TLS connected=%d, error=%d (%s), heap=%u\n",
                  ok, code, error, ESP.getFreeHeap());
    client.stop();
}

static void check_serial_cmd() {
    while (Serial.available()) {
        char c = Serial.read();
        if (c == '\n' || c == '\r') {
            cmd_buf[cmd_pos] = '\0';
            if (strcmp(cmd_buf, "screenshot") == 0) send_screenshot();
            else if (strcmp(cmd_buf, "buzz") == 0) {
                Serial.println(notifications_test_message(notifications_test(Notice::Available)));
            }
            else if (strcmp(cmd_buf, "netdiag") == 0) check_network_connection();
            else if (strcmp(cmd_buf, "rotate") == 0) display_hal_rotate_ccw();
            cmd_pos = 0;
        } else if (cmd_pos < CMD_BUF_SIZE - 1) {
            cmd_buf[cmd_pos++] = c;
        }
    }
}

// Each board provides this. Must bring up the shared I2C bus (Wire.begin
// with the board's SDA/SCL pins) and any board-private hardware that has
// to settle before display/touch (e.g. an IO expander gating the LCD
// reset line). Called exactly once at the start of setup().
extern "C" void board_init(void);

// The 60s usage poll runs a TLS handshake + JSON inside loop(); the default
// 8 KB loop-task stack leaves little headroom for mbedTLS.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

void setup() {
    Serial.begin(115200);
    Serial.printf("Boot: reset reason %d\n", (int)esp_reset_reason());
    delay(300);
    Serial.println("{\"ready\":true}");

    board_init();

    display_hal_init();
    display_hal_begin();
    settings_init();    // local UI prefs only; never touches WiFi/account data
    notifications_init();
    idle_init();        // takes over panel brightness and starts the idle timer
    brightness_init();  // load the user's saved brightness level and apply via idle

    power_hal_init();
    imu_hal_init();
    sound_hal_init();
    touch_hal_init();

    // ---- LVGL ----
    const int W = board_caps().width;
    const int H = board_caps().height;

    lv_init();
    lv_tick_set_cb(my_tick);

    const auto buffers = draw_buffers::plan(W, LV_HAS_PSRAM);
    buf1 = (uint16_t*)heap_caps_malloc(buffers.bytes_per_buffer, LV_BUF_CAPS);
    if (buffers.double_buffer)
        buf2 = (uint16_t*)heap_caps_malloc(buffers.bytes_per_buffer, LV_BUF_CAPS);
    if (!buf1 || (buffers.double_buffer && !buf2)) {
        Serial.println("LVGL: draw buffer allocation failed; startup stopped");
        for (;;) delay(1000);  // Never hand LVGL a null buffer or reboot-loop.
    }

    lv_display_t* disp = lv_display_create(W, H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(disp, my_flush_cb);
    lv_display_set_buffers(disp, buf1, buf2, buffers.bytes_per_buffer,
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_add_event_cb(disp, rounder_cb, LV_EVENT_INVALIDATE_AREA, NULL);

    lv_indev_t* indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, my_touch_cb);
    lv_indev_set_long_press_time(indev, 800);  // Deliberate hold opens settings.

    // ui_init() must run before net_init(): net_init() paints the WiFi
    // setup/connecting hint onto the panel (via ui_update_net_status +
    // lv_timer_handler pumping — see pump_ui() in net.cpp) while blocked
    // on the captive portal or the WiFi-connect wait, and it needs the
    // LVGL widgets built to do that instead of leaving the panel black.
    ui_init();

    // Blocks until connected to WiFi (or falls into the captive-portal
    // provisioning loop, which never returns until creds are saved + the
    // device reboots). net_init()/provisioning_run() pump lv_timer_handler()
    // during that block so the setup/connecting screen stays live.
    net_init();
    input_hal_init();

    ui_update_net_status(net_state(), net_ip());
    ui_update_battery(power_hal_battery_pct(), power_hal_is_charging());
    ui_show_screen(SCREEN_SPLASH);

    Serial.printf("Dashboard ready (%s, %dx%d), waiting for data over WiFi...\n",
        board_caps().name, W, H);
}

static NetState last_net = (NetState)-1;

static void shutdown_device(void) {
    sound_hal_stop();
    Serial.println("PWR held 3s: requesting PMU shutdown");
    idle_consume_wake_press();
    display_hal_set_brightness(brightness_get());
    ui_show_shutdown();
    delay(700);  // Let the user see the fully rendered message before power-off.
    power_hal_shutdown();

    // Success never returns. Do not silently substitute display-off or keep
    // the firmware frozen if the PMU/I2C request failed (or USB prevents off).
    Serial.println("PMU shutdown failed: CPU still running");
    ui_show_shutdown(true);
    delay(1500);
    ui_hide_shutdown();
    idle_note_activity();
}

void loop() {
    idle_tick();
    lv_timer_handler();
    ui_tick_anim();
    net_tick();
    power_hal_tick();
    imu_hal_tick();
    notifications_tick();
    // Setup/WiFi and the splash are ready. Consume once even when muted, so
    // reconnect, login, enabling sound or later clock sync cannot replay it.
    notifications_boot_once();
    sound_hal_tick();
    splash_tick();
    settings_ui_tick();
    // Rotation transition (blank + ramp) would fight the idle fade — skip
    // ticks while the panel is dark. A rotation that happens during sleep
    // is detected by the next tick after wake and ramped in then.
    if (!idle_is_asleep()) display_hal_tick();

    // ---- Physical buttons ----
    //   PRIMARY   → wake; hold alone ~3s + release → wipe WiFi credentials
    //   PRIMARY + PWR short → rotate CCW (supported boards), suppress reset
    //   SECONDARY → settings menu (KEY, where present)
    //   PWR       → on splash: cycle animations; on usage: cycle brightness
    //   PWR alone held 3s → "Shutdown..." + PMU power-off on supported boards
    // First press from sleep is consumed as a wake-only event by
    // idle_consume_wake_press(); activity bookkeeping happens inside it so
    // no separate idle_note_activity() call is needed here.
    {
        static ButtonGestures gestures;
        static MenuButton menu_button;
        const bool boot_held = input_hal_is_held(INPUT_BTN_PRIMARY);
        const bool power_held = power_hal_pwr_is_held();
        bool power_short = power_hal_pwr_pressed();
        auto actions = gestures.update(millis(), boot_held,
                                       power_held, power_hal_pwr_down(),
                                       power_short, power_hal_can_shutdown());
        if (actions.shutdown) {
            shutdown_device();
            return;  // A failed request must not also trigger a short press/poll.
        }
        if (actions.wake) idle_consume_wake_press();
        if (menu_button.update(millis(), board_caps().button_count > 1 &&
                               input_hal_is_held(INPUT_BTN_SECONDARY),
                               boot_held || power_held || power_short)) {
            if (!idle_consume_wake_press()) settings_ui_toggle();
        }
        if (actions.rotate) {
            idle_consume_wake_press();
            display_hal_rotate_ccw();
        }
        // Reset only AFTER a standalone BOOT hold is released. Any chord
        // cancels this for the entire hold, regardless of release order.
        if (actions.reset_wifi) {
            Serial.println("BOOT long-press released: clearing WiFi creds, re-provisioning");
            wifi_creds_clear();
            ESP.restart();
        }

        if (actions.power_short) {
            if (!idle_consume_wake_press()) {
                // On splash: cycle animations. On the usage view: cycle
                // screen brightness (single non-splash view, no more screens).
                if (settings_ui_is_open()) settings_ui_refresh(brightness_cycle());
                else if (ui_get_current_screen() == SCREEN_SPLASH) splash_next();
                else brightness_cycle();
            }
        }
    }

    NetState ns = net_state();
    if (ns != last_net) {
        last_net = ns;
        ui_update_net_status(ns, net_ip());
    }

    // On-device usage poll (replaces the host daemon's /usage POST once
    // logged in): once every 60s while online + logged in, plus immediately
    // on first entering that state. claude_poll() blocks ~1-3s on HTTPS —
    // an acceptable once-a-minute stall for a single-purpose display.
    // Transport failures retry after 10s. HTTP failures/bad headers retain
    // the 60s interval, avoiding fast retries against a rate-limited server.
    {
        static uint32_t last_poll = 0;
        static uint32_t poll_interval = 60000;
        static bool     polled_since_ok = false;
        if (ns == NET_ONLINE_OK) {
            if (!polled_since_ok || millis() - last_poll >= poll_interval) {
                last_poll = millis();
                polled_since_ok = true;
                UsageData u{};
                bool ok = claude_poll(u);
                if (ok) {
                    apply_usage(u);
                    notifications_on_usage(u.limits);  // local poll only, never HTTP /usage
                } else Serial.println("usage poll failed; retaining previous usage");
                poll_interval = ok ? 60000 : claude_poll_retry_ms();
            }
        } else {
            polled_since_ok = false;
        }
    }

    static int  last_pct      = -2;
    static bool last_charging = false;
    int  pct      = power_hal_battery_pct();
    bool charging = power_hal_is_charging();
    if (pct != last_pct || charging != last_charging) {
        last_pct = pct;
        last_charging = charging;
        ui_update_battery(pct, charging);
    }

    check_serial_cmd();

    // Usage updates now arrive over the HTTP /usage POST handler in net.cpp,
    // which parses the JSON and calls ui_update() directly (also drives the
    // splash rate-matching). Only the validated local poll drives sounds.

    delay(5);
}
