#include "splash.h"
#include "splash_animations.h"
#include "theme.h"
#include "usage_rate.h"
#include "settings.h"
#include "animation_policy.h"
#include "hal/board_caps.h"
#include <Arduino.h>
#include <string.h>
#include <esp_heap_caps.h>

static_assert(SPLASH_ANIM_COUNT == settings_state::ANIMATION_COUNT,
              "Animation catalog changed: review the persisted index/mask format");

// 20×20 grid. CELL sized so the canvas fits the smaller display dimension —
// the canvas is square and centered, so on portrait or letterboxed panels
// it leaves vertical margin rather than cropping.
#define GRID         20
static int  cell      = 24;        // recomputed in splash_init()
static int  canvas_w  = GRID * 24;
static int  canvas_h  = GRID * 24;

// Background fallback when palette is missing
#define COL_EMPTY    0x0000  // true black (matches THEME_BG)

LV_FONT_DECLARE(font_styrene_28);

static lv_obj_t *splash_container = NULL;
static lv_obj_t *canvas = NULL;
static lv_obj_t *label_status = NULL;     // shown only when no animations loaded
static uint16_t *canvas_buf = NULL;        // 480x480 RGB565 (PSRAM)

static uint16_t cur_anim = 0;
static uint16_t cur_frame = 0;
static uint32_t frame_started_ms = 0;
static uint32_t last_pick_ms = 0;
static bool active = false;

// While splash is showing, auto-cycle to the next animation in the current
// rate-driven group every this many ms.
#define SPLASH_ROTATE_INTERVAL_MS 20000

// Usage-rate animation groups: 4 groups × up to 4 animations each.
// Filled at init by matching literal names from splash_anims[].
#define GROUP_COUNT 4
#define GROUP_MAX   4
static int8_t  group_lists[GROUP_COUNT][GROUP_MAX];
static uint8_t group_size[GROUP_COUNT] = {0};
static uint8_t group_rotation[GROUP_COUNT] = {0};

static const char* GROUP_NAMES[GROUP_COUNT][GROUP_MAX] = {
    // Group 0 — idle / sleepy
    { "expression sleep", "idle breathe", "idle blink", "expression wink" },
    // Group 1 — normal pace
    { "idle look around", "work think", "work coding", NULL },
    // Group 2 — active
    { "dance sway", "expression surprise", "dance bounce", NULL },
    // Group 3 — heavy
    { "dance bounce dj", "dance sway dj", "dance djmix", NULL },
};

static void resolve_group_lists(void) {
    for (int g = 0; g < GROUP_COUNT; g++) {
        group_size[g] = 0;
        for (int s = 0; s < GROUP_MAX; s++) {
            group_lists[g][s] = -1;
            const char* want = GROUP_NAMES[g][s];
            if (!want) continue;
            for (int i = 0; i < SPLASH_ANIM_COUNT; i++) {
                if (strcmp(splash_anims[i].name, want) == 0) {
                    group_lists[g][group_size[g]++] = (int8_t)i;
                    break;
                }
            }
        }
    }
}

static uint16_t *row_buf = NULL;   // scratch row, sized to canvas_w

static void draw_cells(lv_event_t* e, const uint8_t* cells,
                       const uint16_t* palette, int cell_size) {
    if (!cells) return;
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t bounds;
    lv_obj_get_coords(lv_event_get_target_obj(e), &bounds);
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_opa = LV_OPA_COVER;
    for (int gy = 0; gy < GRID; gy++) {
        for (int gx = 0; gx < GRID;) {
            uint8_t code = cells[gy * GRID + gx];
            int end = gx + 1;
            while (end < GRID && cells[gy * GRID + end] == code) end++;
            uint16_t color = (palette && code < SPLASH_PALETTE_SIZE)
                ? palette[code] : COL_EMPTY;
            dsc.bg_color = lv_color_make(
                ((color >> 11) & 0x1f) * 255 / 31,
                ((color >> 5) & 0x3f) * 255 / 63,
                (color & 0x1f) * 255 / 31);
            lv_area_t area = {
                bounds.x1 + gx * cell_size, bounds.y1 + gy * cell_size,
                bounds.x1 + end * cell_size - 1, bounds.y1 + (gy + 1) * cell_size - 1
            };
            lv_draw_rect(layer, &dsc, &area);
            gx = end;
        }
    }
}

#ifndef BOARD_HAS_PSRAM
// Render pixel runs directly into LVGL's existing draw strips. Keeping an
// additional RGB565 canvas used 80 KB on the C6 and starved TLS handshakes.
static const uint8_t *direct_cells = NULL;
static const uint16_t *direct_palette = NULL;
static void draw_pixel_frame(lv_event_t* e) {
    draw_cells(e, direct_cells, direct_palette, cell);
}
#endif

struct Preview {
    lv_obj_t* object = nullptr;
    uint8_t animation = 0;
    uint16_t frame = 0;
    uint32_t started = 0;
    int cell = 1;
};
static Preview preview;

static void preview_event(lv_event_t* e) {
    if (lv_event_get_code(e) == LV_EVENT_DELETE) { preview.object = nullptr; return; }
    const auto& a = splash_anims[preview.animation];
    if (a.frame_count) draw_cells(e, a.frames[preview.frame], a.palette, preview.cell);
}

uint8_t splash_animation_count(void) { return SPLASH_ANIM_COUNT; }
uint8_t splash_current_animation(void) { return cur_anim; }
const char* splash_animation_name(uint8_t index) {
    return index < SPLASH_ANIM_COUNT ? splash_anims[index].name : "Unknown";
}

void splash_preview_destroy(void) {
    if (preview.object) lv_obj_delete(preview.object);
    preview.object = nullptr;
}

lv_obj_t* splash_preview_create(lv_obj_t* parent, uint8_t index, int px) {
    splash_preview_destroy();
    preview.cell = px / GRID;
    if (preview.cell < 1) preview.cell = 1;
    preview.object = lv_obj_create(parent);
    lv_obj_remove_style_all(preview.object);
    lv_obj_set_size(preview.object, preview.cell * GRID, preview.cell * GRID);
    lv_obj_remove_flag(preview.object, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(preview.object, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(preview.object, preview_event, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_add_event_cb(preview.object, preview_event, LV_EVENT_DELETE, nullptr);
    splash_preview_select(index);
    return preview.object;
}

void splash_preview_select(uint8_t index) {
    if (index >= SPLASH_ANIM_COUNT) return;
    preview.animation = index;
    preview.frame = 0;
    preview.started = millis();
    if (preview.object) lv_obj_invalidate(preview.object);
}

void splash_preview_tick(void) {
    if (!preview.object) return;
    const auto& a = splash_anims[preview.animation];
    if (!a.frame_count || millis() - preview.started < a.holds[preview.frame]) return;
    preview.frame = (preview.frame + 1) % a.frame_count;
    preview.started = millis();
    lv_obj_invalidate(preview.object);
}

static void render_frame(const uint8_t *cells, const uint16_t *palette) {
#ifndef BOARD_HAS_PSRAM
    direct_cells = cells;
    direct_palette = palette;
#else
    if (!row_buf || !canvas_buf) return;
    for (int gy = 0; gy < GRID; gy++) {
        for (int gx = 0; gx < GRID; gx++) {
            uint8_t code = cells[gy * GRID + gx];
            uint16_t color = (palette && code < SPLASH_PALETTE_SIZE) ? palette[code] : COL_EMPTY;
            uint16_t *p = &row_buf[gx * cell];
            for (int i = 0; i < cell; i++) p[i] = color;
        }
        for (int dy = 0; dy < cell; dy++) {
            memcpy(&canvas_buf[(gy * cell + dy) * canvas_w], row_buf, canvas_w * 2);
        }
    }
#endif
    if (canvas) lv_obj_invalidate(canvas);
}

// ---- Mini creature: a small animated creature for embedding in other screens
//      (e.g. the idle "sleeping" indicator). Self-contained — its own canvas and
//      buffer, independent of the full-screen splash above. ----
static lv_obj_t  *mini_canvas = NULL;
static uint16_t  *mini_buf = NULL;
static int        mini_cell = 0;
static int        mini_w = 0;
static const splash_anim_def_t *mini_anim = NULL;
static uint16_t   mini_frame = 0;
static uint32_t   mini_started = 0;

static void mini_render(void) {
    if (!mini_buf || !mini_anim) return;
    const uint8_t *cells = mini_anim->frames[mini_frame];
    const uint16_t *pal = mini_anim->palette;
    for (int gy = 0; gy < GRID; gy++) {
        for (int gx = 0; gx < GRID; gx++) {
            uint8_t code = cells[gy * GRID + gx];
            uint16_t color = (pal && code < SPLASH_PALETTE_SIZE) ? pal[code] : COL_EMPTY;
            for (int dy = 0; dy < mini_cell; dy++) {
                uint16_t *dst = &mini_buf[(gy * mini_cell + dy) * mini_w + gx * mini_cell];
                for (int dx = 0; dx < mini_cell; dx++) dst[dx] = color;
            }
        }
    }
    if (mini_canvas) lv_obj_invalidate(mini_canvas);
}

lv_obj_t* splash_mini_create(lv_obj_t *parent, const char *anim_name, int px) {
    mini_anim = NULL;
    for (int i = 0; i < SPLASH_ANIM_COUNT; i++) {
        if (strcmp(splash_anims[i].name, anim_name) == 0) { mini_anim = &splash_anims[i]; break; }
    }
    if (!mini_anim) return NULL;
    mini_cell = px / GRID;
    if (mini_cell < 1) mini_cell = 1;
    mini_w = GRID * mini_cell;
#ifdef BOARD_HAS_PSRAM
    const uint32_t caps = MALLOC_CAP_SPIRAM;
#else
    const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
#endif
    mini_buf = (uint16_t*)heap_caps_malloc(mini_w * mini_w * 2, caps);
    if (!mini_buf) return NULL;
    mini_canvas = lv_canvas_create(parent);
    lv_canvas_set_buffer(mini_canvas, mini_buf, mini_w, mini_w, LV_COLOR_FORMAT_RGB565);
    mini_frame = 0;
    mini_started = millis();
    mini_render();
    return mini_canvas;
}

void splash_mini_tick(void) {
    if (!mini_buf || !mini_anim || mini_anim->frame_count == 0) return;
    if (millis() - mini_started < mini_anim->holds[mini_frame]) return;
    mini_started = millis();
    mini_frame = (mini_frame + 1) % mini_anim->frame_count;
    mini_render();
}

static void show_placeholder() {
    // Solid dark background + centered status label.
    if (canvas_buf) {
        for (int i = 0; i < canvas_w * canvas_h; i++) canvas_buf[i] = COL_EMPTY;
    }
    if (canvas) lv_obj_invalidate(canvas);
    if (label_status) lv_obj_clear_flag(label_status, LV_OBJ_FLAG_HIDDEN);
}

void splash_init(lv_obj_t *parent) {
    const BoardCaps& c = board_caps();
    int min_dim = (c.width < c.height) ? c.width : c.height;
    cell     = min_dim / GRID;       // fits within the smaller display dimension
    if (cell < 4) cell = 4;

#ifdef BOARD_HAS_PSRAM
    const uint32_t canvas_caps = MALLOC_CAP_SPIRAM;
#else
    // Preserve the existing 200-pixel art size, but draw without a canvas
    // buffer so the internal SRAM remains available for WiFi and TLS.
    const int MAX_CELL_NO_PSRAM = 10;
    if (cell > MAX_CELL_NO_PSRAM) cell = MAX_CELL_NO_PSRAM;
#endif

    canvas_w = GRID * cell;
    canvas_h = GRID * cell;

#ifdef BOARD_HAS_PSRAM
    canvas_buf = (uint16_t*)heap_caps_malloc(canvas_w * canvas_h * 2, canvas_caps);
    row_buf    = (uint16_t*)heap_caps_malloc(canvas_w * 2,             canvas_caps);
    if (!canvas_buf || !row_buf) {
        Serial.println("splash: failed to alloc canvas buffer");
        return;
    }
#endif

    splash_container = lv_obj_create(parent);
    lv_obj_set_size(splash_container, c.width, c.height);
    lv_obj_set_pos(splash_container, 0, 0);
    lv_obj_set_style_bg_color(splash_container, THEME_BG, 0);
    lv_obj_set_style_bg_opa(splash_container, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(splash_container, 0, 0);
    lv_obj_set_style_pad_all(splash_container, 0, 0);
    lv_obj_clear_flag(splash_container, LV_OBJ_FLAG_SCROLLABLE);

#ifdef BOARD_HAS_PSRAM
    canvas = lv_canvas_create(splash_container);
    lv_canvas_set_buffer(canvas, canvas_buf, canvas_w, canvas_h, LV_COLOR_FORMAT_RGB565);
#else
    canvas = lv_obj_create(splash_container);
    lv_obj_remove_style_all(canvas);
    lv_obj_set_size(canvas, canvas_w, canvas_h);
    lv_obj_clear_flag(canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(canvas, draw_pixel_frame, LV_EVENT_DRAW_MAIN, NULL);
#endif
    lv_obj_center(canvas);

    // Placeholder label (visible only when no animations are loaded)
    label_status = lv_label_create(splash_container);
    lv_label_set_text(label_status,
        "no animations loaded\n\n"
        "run tools/scrape_claudepix.js\n"
        "then tools/convert_to_c.js");
    lv_obj_set_style_text_font(label_status, &font_styrene_28, 0);
    lv_obj_set_style_text_color(label_status, lv_color_hex(0xb0aea5), 0);
    lv_obj_set_style_text_align(label_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(label_status);

    resolve_group_lists();

    if (SPLASH_ANIM_COUNT == 0) {
        show_placeholder();
    } else {
        lv_obj_add_flag(label_status, LV_OBJ_FLAG_HIDDEN);
        const splash_anim_def_t *a = &splash_anims[0];
        render_frame(a->frames[0], a->palette);
        frame_started_ms = millis();
    }

    lv_obj_add_flag(splash_container, LV_OBJ_FLAG_HIDDEN);
}

void splash_tick(void) {
    if (!active || SPLASH_ANIM_COUNT == 0) return;

    // Auto-rotate to the next animation in the current group.
    if (settings_get().animation_mode != AnimationMode::Pinned &&
        millis() - last_pick_ms >= SPLASH_ROTATE_INTERVAL_MS) {
        splash_pick_for_current_rate();
    }

    const splash_anim_def_t *a = &splash_anims[cur_anim];
    if (a->frame_count == 0) return;

    uint16_t hold = a->holds[cur_frame];
    if (millis() - frame_started_ms >= hold) {
        cur_frame = (cur_frame + 1) % a->frame_count;
        frame_started_ms = millis();
        render_frame(a->frames[cur_frame], a->palette);
    }
}

void splash_next(void) {
    if (SPLASH_ANIM_COUNT == 0) return;
    const auto& settings = settings_get();
    const uint8_t next = settings.animation_mode == AnimationMode::Favorites
        ? animation_policy::next_favorite(settings.favorites, cur_anim)
        : (cur_anim + 1) % SPLASH_ANIM_COUNT;
    if (settings.animation_mode == AnimationMode::Pinned && !settings_pin_animation(next)) return;
    cur_anim = next;
    cur_frame = 0;
    frame_started_ms = millis();
    last_pick_ms = frame_started_ms;
    const splash_anim_def_t *a = &splash_anims[cur_anim];
    render_frame(a->frames[0], a->palette);
    Serial.printf("splash: -> %s\n", a->name);
}

void splash_pick_for_current_rate(void) {
    if (SPLASH_ANIM_COUNT == 0) return;
    const auto& settings = settings_get();
    if (settings.animation_mode != AnimationMode::Automatic) {
        cur_anim = settings.animation_mode == AnimationMode::Pinned ? settings.animation
            : animation_policy::next_favorite(settings.favorites, cur_anim);
        cur_frame = 0;
        frame_started_ms = last_pick_ms = millis();
        const auto& a = splash_anims[cur_anim];
        if (a.frame_count) render_frame(a.frames[0], a.palette);
        return;
    }
    int g = usage_rate_group();
    if (g < 0 || g >= GROUP_COUNT) g = 0;
    if (group_size[g] == 0) return;

    uint8_t slot = group_rotation[g] % group_size[g];
    group_rotation[g]++;
    int8_t idx = group_lists[g][slot];
    if (idx < 0) return;

    cur_anim = (uint16_t)idx;
    cur_frame = 0;
    frame_started_ms = millis();
    last_pick_ms = frame_started_ms;
    const splash_anim_def_t *a = &splash_anims[cur_anim];
    render_frame(a->frames[0], a->palette);
}

void splash_preferences_changed(void) {
    if (!active) return;
    if (settings_get().animation_mode == AnimationMode::Favorites) {
        cur_anim = SPLASH_ANIM_COUNT - 1;  // Start from first selected favorite.
    }
    splash_pick_for_current_rate();
}

bool splash_is_active(void) { return active; }

void splash_show(void) {
    splash_pick_for_current_rate();
    if (splash_container) lv_obj_clear_flag(splash_container, LV_OBJ_FLAG_HIDDEN);
    active = true;
}

void splash_hide(void) {
    if (splash_container) lv_obj_add_flag(splash_container, LV_OBJ_FLAG_HIDDEN);
    active = false;
}

lv_obj_t* splash_get_root(void) {
    return splash_container;
}
