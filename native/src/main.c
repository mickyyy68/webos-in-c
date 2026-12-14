#include "np_font.h"
#include "np_gl.h"
#include "np_image.h"
#include "np_luna.h"
#include "np_state.h"

#include <SDL.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define NP_CURSOR_ANIM_MS      75.0f
#define NP_BACKDROP_FADE_MS    300.0f
#define NP_BACKDROP_DEBOUNCE   260u
#define NP_IDLE_CYCLE_MS       22000u
#define NP_TOAST_MS            2600u
#define NP_REFRESH_COOLDOWN_MS 1500u

typedef struct {
    np_tex_id tex;
    int w;
    int h;
} icon_tex;

typedef struct {
    np_tex_id tex;
    int w;
    int h;
    float alpha;
    char path[256];
} bg_slot;

typedef struct {
    float cur_x, cur_w;
    float start_x, start_w;
    float target_x, target_w;
    uint32_t anim_start_ms;
    bool anim_active;
    bool visible;
} slide_cursor;

typedef struct {
    bool attempted;
    np_tex_id tex;
} drawer_icon_cache;

typedef struct {
    int width;
    int height;
    char asset_dir[512];
    char cache_dir[544];
    char app_catalog_path[576];
    char catalog_path[512];

    SDL_Window *win;
    SDL_GLContext gl_ctx;
    np_gl *gl;
    np_fonts *fonts;
    np_luna_ctx *luna;

    np_tv_state tv_state;
    np_blade blades[NP_MAX_BLADES];
    int blade_count;
    np_strip_item strip[NP_MAX_STRIP_ITEMS];
    int strip_count;
    np_app_entry all_apps[NP_MAX_APPS];
    int all_apps_count;
    drawer_icon_cache drawer_icons[NP_MAX_APPS];

    np_catalog catalog;
    int cycle_idx[NP_APP_COUNT];

    np_layout layout;
    np_rect strip_rects[NP_MAX_STRIP_ITEMS];
    float strip_divider_x;
    np_rect strip_dock_rect;

    np_focus focus;
    np_focus saved_main_focus;
    int active_accent_idx;

    slide_cursor tile_cursor;
    slide_cursor strip_cursor;

    /* Dual A/B backdrop crossfade */
    bg_slot bg[2];
    int bg_active;
    bool bg_has_show;
    char show_provider[64];
    char show_year[24];
    char show_title[128];
    bool backdrop_pending;
    uint32_t backdrop_due_ms;
    uint32_t last_cycle_ms;
    uint32_t last_refresh_ms;
    int state_retries_left;
    uint32_t state_retry_at_ms;
    int backdrop_retries_left;
    uint32_t backdrop_retry_at_ms;

    /* Drawer scroll */
    float drawer_scroll_y;
    bool drawer_open;

    /* Clock */
    char clock_time[16];
    char clock_date[64];
    time_t last_clock_sec;

    /* Toast */
    char toast_text[128];
    uint32_t toast_until_ms;

    /* Pre-rasterized brand & dock icons */
    icon_tex app_icons[NP_APP_COUNT];
    icon_tex icon_gamepad;
    icon_tex icon_plug;
    icon_tex icon_grid;
    icon_tex icon_gear;

    bool running;
    bool is_hidden;
} app_ctx;

static np_color rgba_u8(uint8_t r, uint8_t g, uint8_t b, float a) {
    np_color c = { r / 255.0f, g / 255.0f, b / 255.0f, a };
    return c;
}

static void show_toast(app_ctx *app, const char *text) {
    if (!text) return;
    strncpy(app->toast_text, text, sizeof(app->toast_text) - 1);
    app->toast_text[sizeof(app->toast_text) - 1] = '\0';
    app->toast_until_ms = SDL_GetTicks() + NP_TOAST_MS;
}

static void load_icon_file(app_ctx *app, const char *name, icon_tex *out) {
    char path[600];
    snprintf(path, sizeof(path), "%s/icons/%s.png", app->asset_dir, name);
    np_image img;
    if (np_image_load(path, &img)) {
        out->tex = np_gl_upload_rgba(img.rgba, img.width, img.height);
        out->w = img.width;
        out->h = img.height;
        np_image_free(&img);
    }
}

static void free_drawer_icons(app_ctx *app) {
    for (int i = 0; i < NP_MAX_APPS; i++) {
        if (app->drawer_icons[i].tex) {
            np_gl_delete_tex(app->drawer_icons[i].tex);
            app->drawer_icons[i].tex = 0;
        }
        app->drawer_icons[i].attempted = false;
    }
}

static void measure_strip_layout(app_ctx *app) {
    float vw = (float)app->width * 0.01f;
    int font_px = (int)lroundf(1.04f * vw);
    int sub_px = (int)lroundf(0.98f * vw);
    float pad_x = 1.05f * vw;
    float pad_y = 0.52f * vw;
    float item_gap = 0.48f * vw;
    float dock_pad = 0.36f * vw;
    float dock_gap = 0.28f * vw;
    float icon_sz = 1.14f * vw;
    float dot_sz = 0.44f * vw;
    float item_h = (float)font_px * 1.25f + pad_y * 2.0f;
    float dock_h = item_h + dock_pad * 2.0f;
    float dock_y = (float)app->height - 3.8f * ((float)app->height * 0.01f) - dock_h;
    float x = app->layout.lower_left_x + dock_pad;

    app->strip_divider_x = 0.0f;
    bool added_div = false;

    for (int i = 0; i < app->strip_count; i++) {
        const np_strip_item *it = &app->strip[i];
        if (!added_div && it->kind != NP_STRIP_INPUT && i > 0) {
            added_div = true;
            x += 0.35f * vw;
            app->strip_divider_x = x;
            x += 1.0f + 0.35f * vw + dock_gap;
        }

        float w = pad_x * 2.0f + icon_sz + item_gap;
        if (it->kind == NP_STRIP_INPUT && it->connected) {
            w += dot_sz + item_gap;
        }

        float lbl_w = 0.0f;
        np_fonts_measure(app->fonts, NP_FONT_REGULAR, font_px, 0.02f, false, it->label, &lbl_w, NULL);
        w += lbl_w;

        if (it->sublabel[0]) {
            char sub[48];
            snprintf(sub, sizeof(sub), "\xc2\xb7 %s", it->sublabel);
            float sub_w = 0.0f;
            np_fonts_measure(app->fonts, NP_FONT_REGULAR, sub_px, 0.02f, false, sub, &sub_w, NULL);
            w += item_gap + sub_w;
        }

        app->strip_rects[i] = (np_rect){ x, dock_y + dock_pad, w, item_h };
        x += w + dock_gap;
    }

    float dock_w = (x - dock_gap) - app->layout.lower_left_x + dock_pad;
    app->strip_dock_rect = (np_rect){ app->layout.lower_left_x, dock_y, dock_w, dock_h };
    app->layout.lower_center_y = dock_y + dock_h * 0.5f;
}

static void cursor_move_to(slide_cursor *c, float x, float w, bool snap) {
    uint32_t now = SDL_GetTicks();
    if (snap || !c->visible) {
        c->cur_x = c->start_x = c->target_x = x;
        c->cur_w = c->start_w = c->target_w = w;
        c->anim_active = false;
        c->visible = true;
        return;
    }
    c->start_x = c->cur_x;
    c->start_w = c->cur_w;
    c->target_x = x;
    c->target_w = w;
    c->anim_start_ms = now;
    c->anim_active = true;
    c->visible = true;
}

static void cursor_update(slide_cursor *c, uint32_t now) {
    if (!c->anim_active) return;
    float t = (float)(now - c->anim_start_ms) / NP_CURSOR_ANIM_MS;
    if (t >= 1.0f) {
        c->cur_x = c->target_x;
        c->cur_w = c->target_w;
        c->anim_active = false;
    } else {
        float e = np_ease_out_cubic(t);
        c->cur_x = c->start_x + (c->target_x - c->start_x) * e;
        c->cur_w = c->start_w + (c->target_w - c->start_w) * e;
    }
}

static void apply_backdrop_show(app_ctx *app, const np_show *show, int app_idx, bool instant) {
    app->active_accent_idx = app_idx;
    if (!show || !show->local_path[0]) {
        app->bg_has_show = false;
        app->show_provider[0] = '\0';
        app->show_year[0] = '\0';
        app->show_title[0] = '\0';
        return;
    }

    strncpy(app->show_provider, show->provider_label, sizeof(app->show_provider) - 1);
    if (show->year[0]) {
        snprintf(app->show_year, sizeof(app->show_year), " \xc2\xb7 %s", show->year);
    } else {
        app->show_year[0] = '\0';
    }
    strncpy(app->show_title, show->title, sizeof(app->show_title) - 1);
    app->bg_has_show = true;

    bg_slot *cur = &app->bg[app->bg_active];
    if (cur->tex && strcmp(cur->path, show->local_path) == 0) {
        if (instant) cur->alpha = 1.0f;
        return;
    }

    np_image img;
    if (!np_image_load(show->local_path, &img)) {
        app->bg_has_show = false;
        return;
    }

    int next_slot = 1 - app->bg_active;
    bg_slot *dst = &app->bg[next_slot];
    if (dst->tex) np_gl_delete_tex(dst->tex);
    dst->tex = np_gl_upload_rgba(img.rgba, img.width, img.height);
    dst->w = img.width;
    dst->h = img.height;
    strncpy(dst->path, show->local_path, sizeof(dst->path) - 1);
    np_image_free(&img);

    if (instant) {
        dst->alpha = 1.0f;
        cur->alpha = 0.0f;
    } else {
        dst->alpha = 0.0f;
    }
    app->bg_active = next_slot;
}

static void trigger_backdrop_for_focus(app_ctx *app, bool immediate) {
    if (app->focus.zone != NP_ZONE_BLADES) return;
    if (app->focus.index < 0 || app->focus.index >= app->blade_count) return;

    int app_idx = app->blades[app->focus.index].theme_index;
    app->active_accent_idx = app_idx;
    if (immediate) {
        app->backdrop_pending = false;
        const np_show *show = np_pick_backdrop(&app->catalog, app_idx, app->cycle_idx[app_idx]);
        apply_backdrop_show(app, show, app_idx, true);
        app->last_cycle_ms = SDL_GetTicks();
    } else {
        app->backdrop_pending = true;
        app->backdrop_due_ms = SDL_GetTicks() + NP_BACKDROP_DEBOUNCE;
    }
}

static void set_focus(app_ctx *app, np_focus next, bool immediate_backdrop) {
    np_zone prev_zone = app->focus.zone;
    app->focus = next;

    if (next.zone == NP_ZONE_BLADES && next.index >= 0 && next.index < app->blade_count) {
        np_rect r = app->layout.blade_rects[next.index];
        cursor_move_to(&app->tile_cursor, r.x, r.w, prev_zone != NP_ZONE_BLADES);
        app->strip_cursor.visible = false;
        app->active_accent_idx = app->blades[next.index].theme_index;
        trigger_backdrop_for_focus(app, immediate_backdrop);
    } else if (next.zone == NP_ZONE_STRIP && next.index >= 0 && next.index < app->strip_count) {
        np_rect r = app->strip_rects[next.index];
        cursor_move_to(&app->strip_cursor, r.x, r.w, prev_zone != NP_ZONE_STRIP);
        app->tile_cursor.visible = false;
    } else if (next.zone == NP_ZONE_DRAWER) {
        app->tile_cursor.visible = false;
        app->strip_cursor.visible = false;
        /* Keep focused drawer tile scrolled into view */
        int row = next.index / NP_DRAWER_COLS;
        float row_step = app->layout.drawer_tile_h + app->layout.drawer_gap;
        float tile_top = (float)row * row_step;
        float tile_bot = tile_top + app->layout.drawer_tile_h;
        float view_h = app->layout.drawer_grid.h;
        if (tile_top < app->drawer_scroll_y) {
            app->drawer_scroll_y = tile_top;
        } else if (tile_bot > app->drawer_scroll_y + view_h) {
            app->drawer_scroll_y = tile_bot - view_h;
        }
        if (app->drawer_scroll_y < 0.0f) app->drawer_scroll_y = 0.0f;
    }
}

static void open_drawer(app_ctx *app) {
    app->saved_main_focus = app->focus;
    app->drawer_open = true;
    app->drawer_scroll_y = 0.0f;
    set_focus(app, (np_focus){ NP_ZONE_DRAWER, 0 }, false);
}

static void close_drawer(app_ctx *app) {
    app->drawer_open = false;
    set_focus(app, app->saved_main_focus, false);
}

static void launch_app(app_ctx *app, const char *app_id, const char *title,
                       bool fallback_store, const char *store_query) {
    char msg[128];
    snprintf(msg, sizeof(msg), "Apertura %s\xe2\x80\xa6", title ? title : app_id);
    show_toast(app, msg);
    np_luna_request_launch(app->luna, app_id, title, fallback_store, store_query);
}

static void activate_current(app_ctx *app) {
    if (app->focus.zone == NP_ZONE_BLADES) {
        if (app->focus.index < 0 || app->focus.index >= app->blade_count) return;
        const np_blade *b = &app->blades[app->focus.index];
        launch_app(app, b->app_id, b->title, !b->installed, b->store_query);
    } else if (app->focus.zone == NP_ZONE_STRIP) {
        if (app->focus.index < 0 || app->focus.index >= app->strip_count) return;
        const np_strip_item *it = &app->strip[app->focus.index];
        if (it->kind == NP_STRIP_ALL_APPS) {
            open_drawer(app);
        } else if (it->app_id[0]) {
            launch_app(app, it->app_id, it->label, false, "");
        }
    } else if (app->focus.zone == NP_ZONE_DRAWER) {
        if (app->focus.index < 0 || app->focus.index >= app->all_apps_count) return;
        const np_app_entry *a = &app->all_apps[app->focus.index];
        char id_copy[96], title_copy[96];
        strncpy(id_copy, a->id, sizeof(id_copy) - 1);
        id_copy[sizeof(id_copy) - 1] = '\0';
        strncpy(title_copy, a->title[0] ? a->title : a->id, sizeof(title_copy) - 1);
        title_copy[sizeof(title_copy) - 1] = '\0';
        close_drawer(app);
        launch_app(app, id_copy, title_copy, false, "");
    }
}

static void rebuild_state_views(app_ctx *app, bool immediate_backdrop) {
    app->blade_count = np_build_blades(&app->tv_state, app->blades);
    app->strip_count = np_build_bottom_strip(&app->tv_state, app->strip);
    app->all_apps_count = np_build_all_apps(&app->tv_state, app->all_apps, NP_MAX_APPS);
    free_drawer_icons(app);

    np_compute_layout(app->width, app->height, app->blade_count, &app->layout);
    measure_strip_layout(app);

    if (app->focus.zone == NP_ZONE_BLADES && app->focus.index >= app->blade_count) {
        app->focus.index = app->blade_count - 1;
    } else if (app->focus.zone == NP_ZONE_STRIP && app->focus.index >= app->strip_count) {
        app->focus.index = app->strip_count - 1;
    } else if (app->focus.zone == NP_ZONE_DRAWER && app->all_apps_count > 0 &&
               app->focus.index >= app->all_apps_count) {
        app->focus.index = app->all_apps_count - 1;
    }

    set_focus(app, app->focus, immediate_backdrop);
}

static void refresh_clock(app_ctx *app) {
    time_t now = time(NULL);
    if (now == app->last_clock_sec) return;
    app->last_clock_sec = now;
    struct tm local_tm;
    localtime_r(&now, &local_tm);
    np_format_italian_clock(&local_tm, app->clock_time, sizeof(app->clock_time),
                            app->clock_date, sizeof(app->clock_date));
}

static void refresh_state_if_due(app_ctx *app, bool force) {
    uint32_t now = SDL_GetTicks();
    if (!force && app->last_refresh_ms && (now - app->last_refresh_ms) < NP_REFRESH_COOLDOWN_MS) {
        return;
    }
    app->last_refresh_ms = now;
    np_luna_request_state(app->luna);
}

static bool hit_test(np_rect r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

static void handle_pointer(app_ctx *app, float mx, float my, bool clicked) {
    if (app->drawer_open) {
        if (!hit_test(app->layout.drawer_grid, mx, my)) return;
        float rx = mx - app->layout.drawer_grid.x;
        float ry = my - app->layout.drawer_grid.y + app->drawer_scroll_y;
        float col_step = app->layout.drawer_tile_w + app->layout.drawer_gap;
        float row_step = app->layout.drawer_tile_h + app->layout.drawer_gap;
        int col = (int)(rx / col_step);
        int row = (int)(ry / row_step);
        if (col >= 0 && col < NP_DRAWER_COLS && row >= 0) {
            int idx = row * NP_DRAWER_COLS + col;
            if (idx >= 0 && idx < app->all_apps_count) {
                set_focus(app, (np_focus){ NP_ZONE_DRAWER, idx }, false);
                if (clicked) activate_current(app);
            }
        }
        return;
    }

    for (int i = 0; i < app->blade_count; i++) {
        if (hit_test(app->layout.blade_rects[i], mx, my)) {
            if (app->focus.zone != NP_ZONE_BLADES || app->focus.index != i) {
                set_focus(app, (np_focus){ NP_ZONE_BLADES, i }, false);
            }
            if (clicked) activate_current(app);
            return;
        }
    }
    for (int i = 0; i < app->strip_count; i++) {
        if (hit_test(app->strip_rects[i], mx, my)) {
            if (app->focus.zone != NP_ZONE_STRIP || app->focus.index != i) {
                set_focus(app, (np_focus){ NP_ZONE_STRIP, i }, false);
            }
            if (clicked) activate_current(app);
            return;
        }
    }
}

#ifdef NP_PLATFORM_WEBOS
/* LG webOS 25 libSDL2-2.0.so.0.14.0 adds a 4-byte `which` field after windowID
   in SDL_KeyboardEvent (offset 0x0c), shifting state/repeat to 0x10/0x11 and
   keysym.{scancode,sym,mod} to 0x14/0x18/0x1c. */
typedef struct {
    Uint32 type;
    Uint32 timestamp;
    Uint32 windowID;
    Uint32 which;
    Uint8 state;
    Uint8 repeat;
    Uint8 padding2;
    Uint8 padding3;
    SDL_Keysym keysym;
} np_webos_keyboard_event;
_Static_assert(__builtin_offsetof(np_webos_keyboard_event, keysym.scancode) == 0x14, "webOS scancode offset");
_Static_assert(__builtin_offsetof(np_webos_keyboard_event, keysym.sym) == 0x18, "webOS sym offset");
#endif

static void handle_keydown(app_ctx *app, SDL_Keycode sym, SDL_Scancode sc) {
    /* Back key: webOS sends SDLK_AC_BACK / 461 / Escape / Backspace.
       Closes drawer, NEVER exits launcher. */
    if (sym == SDLK_AC_BACK || sym == SDLK_ESCAPE || sym == SDLK_BACKSPACE || sym == (SDL_Keycode)461 ||
        sc == SDL_SCANCODE_AC_BACK || sc == SDL_SCANCODE_ESCAPE) {
        if (app->drawer_open) {
            close_drawer(app);
        }
        return;
    }

    if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_SELECT ||
        sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER || sc == SDL_SCANCODE_SELECT) {
        activate_current(app);
        return;
    }

    int dir = -1;
    if (sym == SDLK_LEFT || sc == SDL_SCANCODE_LEFT) dir = NP_DIR_LEFT;
    else if (sym == SDLK_RIGHT || sc == SDL_SCANCODE_RIGHT) dir = NP_DIR_RIGHT;
    else if (sym == SDLK_UP || sc == SDL_SCANCODE_UP) dir = NP_DIR_UP;
    else if (sym == SDLK_DOWN || sc == SDL_SCANCODE_DOWN) dir = NP_DIR_DOWN;

    if (dir >= 0) {
        np_nav_dims dims = {
            .blade_count = app->blade_count,
            .strip_count = app->strip_count,
            .drawer_count = app->all_apps_count,
            .drawer_cols = NP_DRAWER_COLS
        };
        np_focus next = np_move_focus(app->focus, (np_dir)dir, dims);
        if (next.zone != app->focus.zone || next.index != app->focus.index) {
            set_focus(app, next, false);
        }
        return;
    }

    /* Number keys 1-8 directly select & launch main apps */
    if (!app->drawer_open && sym >= SDLK_1 && sym <= SDLK_8) {
        int idx = (int)(sym - SDLK_1);
        if (idx >= 0 && idx < app->blade_count) {
            set_focus(app, (np_focus){ NP_ZONE_BLADES, idx }, false);
            activate_current(app);
        }
    }
}

static void save_app_catalog_cache(const app_ctx *app, const char *json, size_t len) {
    if (!app || !app->app_catalog_path[0] || !json || len == 0) return;
    FILE *f = fopen(app->app_catalog_path, "wb");
    if (!f) return;
    fwrite(json, 1, len, f);
    fclose(f);
}

static void poll_luna_results(app_ctx *app) {
    np_luna_result res;
    while (np_luna_poll(app->luna, &res)) {
        if (res.kind == NP_LUNA_REQ_STATE) {
            np_tv_state next;
            if (res.ok && res.json_body && np_parse_tv_state_json(res.json_body, res.json_len, &next)) {
                app->tv_state = next;
                app->state_retries_left = 0;
                app->state_retry_at_ms = 0;
                rebuild_state_views(app, false);
            } else if (app->state_retries_left > 0) {
                app->state_retries_left--;
                app->state_retry_at_ms = SDL_GetTicks() + 1500u;
            }
        } else if (res.kind == NP_LUNA_REQ_BACKDROPS) {
            np_catalog next_cat;
            if (res.ok && res.json_body &&
                np_parse_catalog_json_in(res.json_body, res.json_len, app->cache_dir, true, &next_cat)) {
                app->catalog = next_cat;
                app->backdrop_retries_left = 0;
                app->backdrop_retry_at_ms = 0;
                save_app_catalog_cache(app, res.json_body, res.json_len);
                if (!app->bg_has_show && app->focus.zone == NP_ZONE_BLADES) {
                    trigger_backdrop_for_focus(app, true);
                }
            } else if (app->backdrop_retries_left > 0) {
                app->backdrop_retries_left--;
                app->backdrop_retry_at_ms = SDL_GetTicks() + 1500u;
            }
        } else if (res.kind == NP_LUNA_REQ_LAUNCH) {
            if (res.opened_store) {
                char msg[128];
                snprintf(msg, sizeof(msg), "%s non installata \xe2\x80\x94 apertura Apps", res.title);
                show_toast(app, msg);
            } else if (!res.ok) {
                char msg[128];
                snprintf(msg, sizeof(msg), "Impossibile aprire %s", res.title);
                show_toast(app, msg);
            }
        }
        free(res.json_body);
    }
}

static void render_frame(app_ctx *app, float dt_sec, uint32_t now) {
    float vw = (float)app->width * 0.01f;
    float vh = (float)app->height * 0.01f;
    np_gl *gl = app->gl;

    /* 1. Clear to #040509 + dusk ambient base */
    np_gl_begin_frame(gl, rgba_u8(4, 5, 9, 1.0f));
    np_gl_draw_rounded_rect(gl, app->layout.screen, 0.0f,
                            rgba_u8(7, 10, 20, 1.0f), rgba_u8(4, 5, 9, 1.0f),
                            0.0f, rgba_u8(0, 0, 0, 0.0f));
    np_gl_draw_radial(gl, app->layout.screen, 0.78f, 0.20f, 0.45f, 0.45f, rgba_u8(34, 62, 128, 0.52f));
    np_gl_draw_radial(gl, app->layout.screen, 0.18f, 0.58f, 0.34f, 0.38f, rgba_u8(22, 92, 102, 0.30f));

    /* 2. Dual A/B TMDB cinema backdrop crossfade */
    float fade_step = dt_sec / (NP_BACKDROP_FADE_MS / 1000.0f);
    for (int i = 0; i < 2; i++) {
        float target = (app->bg_has_show && i == app->bg_active) ? 1.0f : 0.0f;
        if (app->bg[i].alpha < target) {
            app->bg[i].alpha = fminf(target, app->bg[i].alpha + fade_step);
        } else if (app->bg[i].alpha > target) {
            app->bg[i].alpha = fmaxf(target, app->bg[i].alpha - fade_step);
        }
    }
    int back_idx = 1 - app->bg_active;
    if (app->bg[back_idx].tex && app->bg[back_idx].alpha > 0.002f) {
        np_gl_draw_tex_cover(gl, app->bg[back_idx].tex, app->bg[back_idx].w, app->bg[back_idx].h,
                             app->layout.backdrop_stage, 0.54f, 0.24f, app->bg[back_idx].alpha);
    }
    if (app->bg[app->bg_active].tex && app->bg[app->bg_active].alpha > 0.002f) {
        np_gl_draw_tex_cover(gl, app->bg[app->bg_active].tex, app->bg[app->bg_active].w, app->bg[app->bg_active].h,
                             app->layout.backdrop_stage, 0.54f, 0.24f, app->bg[app->bg_active].alpha);
    }

    /* 3. Bounded top-right brand glow + cinema veil */
    const np_app_theme *ac_theme = np_get_app_theme(app->active_accent_idx);
    np_color glow = ac_theme->accent;
    glow.a = 0.24f;
    np_gl_draw_radial(gl, app->layout.fx_glow, 0.88f, 0.10f, 0.65f, 0.65f, glow);
    np_gl_draw_cinema_veil(gl, app->layout.screen);

    /* 4. Top-left S O G G I O R N O */
    np_fonts_draw(app->fonts, gl, NP_FONT_REGULAR, (int)lroundf(1.08f * vw),
                  0.34f, true, "Soggiorno",
                  app->layout.room_x, app->layout.room_y, 0.0f,
                  rgba_u8(243, 239, 231, 0.62f));

    /* 5. Top-center show credit */
    if (app->bg_has_show && app->show_title[0]) {
        int meta_px = (int)lroundf(1.02f * vw);
        float prov_w = 0.0f, year_w = 0.0f;
        np_fonts_measure(app->fonts, NP_FONT_MEDIUM, meta_px, 0.28f, true, app->show_provider, &prov_w, NULL);
        if (app->show_year[0]) {
            np_fonts_measure(app->fonts, NP_FONT_MEDIUM, meta_px, 0.28f, true, app->show_year, &year_w, NULL);
        }
        float meta_x = app->layout.show_center_x - (prov_w + year_w) * 0.5f;
        np_fonts_draw(app->fonts, gl, NP_FONT_MEDIUM, meta_px, 0.28f, true,
                      app->show_provider, meta_x, app->layout.show_top_y, 0.0f, ac_theme->accent);
        if (app->show_year[0]) {
            np_fonts_draw(app->fonts, gl, NP_FONT_MEDIUM, meta_px, 0.28f, true,
                          app->show_year, meta_x + prov_w, app->layout.show_top_y, 0.0f,
                          rgba_u8(243, 239, 231, 0.72f));
        }

        int title_px = (int)lroundf(3.3f * vw);
        float title_y = app->layout.show_top_y + (float)meta_px + 1.15f * vh;
        np_fonts_draw_wrapped(app->fonts, gl, NP_FONT_LIGHT, title_px, 0.16f, true,
                              app->show_title, app->layout.show_center_x, title_y,
                              app->layout.show_max_w, 1.1f, 2, 0.5f,
                              rgba_u8(248, 245, 239, 1.0f));
    }

    /* 6. Five centered brand-colored app cards */
    for (int i = 0; i < app->blade_count; i++) {
        bool focused = (app->focus.zone == NP_ZONE_BLADES && app->focus.index == i);
        if (focused) continue; /* Handled by enlarged tile_cursor */
        const np_app_theme *t = np_get_app_theme(app->blades[i].theme_index);
        np_gl_draw_rounded_rect(gl, app->layout.blade_rects[i], app->layout.blade_radius,
                                t->dim_top, t->dim_bot, 1.0f, rgba_u8(255, 255, 255, 0.16f));
    }

    /* Sliding enlarged active card with crisp 2px white rim (zero glow) */
    if (app->tile_cursor.visible) {
        float pad = app->layout.cursor_pad;
        np_rect ref = app->layout.blade_rects[0];
        np_rect cur_r = {
            app->tile_cursor.cur_x - pad,
            ref.y - pad,
            app->tile_cursor.cur_w + pad * 2.0f,
            ref.h + pad * 2.0f
        };
        np_gl_draw_rounded_rect(gl, cur_r, app->layout.cursor_radius,
                                ac_theme->hi_top, ac_theme->hi_bot,
                                2.0f, rgba_u8(255, 255, 255, 0.94f));
    }

    /* Card icons + Canali TV stacked label + uninstalled dot */
    for (int i = 0; i < app->blade_count; i++) {
        bool focused = (app->focus.zone == NP_ZONE_BLADES && app->focus.index == i);
        int tidx = app->blades[i].theme_index;
        const np_app_theme *t = np_get_app_theme(tidx);
        np_rect r = app->layout.blade_rects[i];
        np_color tint = focused ? rgba_u8(255, 255, 255, 1.0f) : rgba_u8(255, 255, 255, 0.84f);

        float iw = t->icon_w_vw * vw;
        float ih = t->icon_h_vw * vw;

        if (tidx == NP_APP_LIVETV || tidx == NP_APP_MEDIASET) {
            const char *sub_lbl = (tidx == NP_APP_MEDIASET) ? "INFINITY" : app->blades[i].title;
            int lbl_px = (int)lroundf(((tidx == NP_APP_MEDIASET) ? 0.68f : 0.76f) * vw);
            float track = (tidx == NP_APP_MEDIASET) ? 0.16f : 0.10f;
            float gap = 0.34f * vw;
            float group_h = ih + gap + (float)lbl_px;
            float top_y = r.y + (r.h - group_h) * 0.5f;
            if (app->app_icons[tidx].tex) {
                np_rect ir = { r.x + (r.w - iw) * 0.5f, top_y, iw, ih };
                np_gl_draw_tex(gl, app->app_icons[tidx].tex, ir, tint);
            }
            np_fonts_draw(app->fonts, gl, NP_FONT_REGULAR, lbl_px, track, true,
                          sub_lbl, r.x + r.w * 0.5f, top_y + ih + gap, 0.5f,
                          focused ? rgba_u8(255, 255, 255, 1.0f) : rgba_u8(255, 255, 255, 0.86f));
        } else if (app->app_icons[tidx].tex) {
            np_rect ir = { r.x + (r.w - iw) * 0.5f, r.y + (r.h - ih) * 0.5f, iw, ih };
            np_gl_draw_tex(gl, app->app_icons[tidx].tex, ir, tint);
        }

        if (!app->blades[i].installed) {
            float dot = 0.42f * vw;
            np_rect dr = { r.x + r.w - 0.75f * vw - dot, r.y + 0.75f * vw, dot, dot };
            np_gl_draw_rounded_rect(gl, dr, dot * 0.5f,
                                    rgba_u8(243, 239, 231, 0.32f), rgba_u8(243, 239, 231, 0.32f),
                                    0.0f, rgba_u8(0, 0, 0, 0.0f));
        }
    }

    /* 7. Bottom Utility Bar: Unified Floating Dock left + borderless Italian date/clock right */
    np_gl_draw_rounded_rect(gl, app->strip_dock_rect, app->strip_dock_rect.h * 0.5f,
                            rgba_u8(255, 255, 255, 0.06f), rgba_u8(255, 255, 255, 0.06f),
                            1.0f, rgba_u8(255, 255, 255, 0.13f));

    if (app->strip_divider_x > 0.0f) {
        float div_h = 1.45f * vw;
        np_rect dr = { app->strip_divider_x, app->layout.lower_center_y - div_h * 0.5f, 1.0f, div_h };
        np_gl_draw_rounded_rect(gl, dr, 0.0f,
                                rgba_u8(255, 255, 255, 0.15f), rgba_u8(255, 255, 255, 0.15f),
                                0.0f, rgba_u8(0, 0, 0, 0.0f));
    }

    if (app->strip_cursor.visible && app->strip_count > 0) {
        np_rect ref = app->strip_rects[0];
        np_rect pill = { app->strip_cursor.cur_x, ref.y, app->strip_cursor.cur_w, ref.h };
        np_gl_draw_rounded_rect(gl, pill, pill.h * 0.5f,
                                rgba_u8(244, 241, 234, 1.0f), rgba_u8(244, 241, 234, 1.0f),
                                0.0f, rgba_u8(0, 0, 0, 0.0f));
    }

    int strip_px = (int)lroundf(1.04f * vw);
    int sub_px = (int)lroundf(0.98f * vw);
    float pad_x = 1.05f * vw;
    float item_gap = 0.48f * vw;
    float icon_sz = 1.14f * vw;
    float dot_sz = 0.44f * vw;

    for (int i = 0; i < app->strip_count; i++) {
        const np_strip_item *it = &app->strip[i];
        np_rect r = app->strip_rects[i];
        bool focused = (app->focus.zone == NP_ZONE_STRIP && app->focus.index == i);

        np_color txt_col = focused ? rgba_u8(9, 11, 16, 1.0f) : rgba_u8(243, 239, 231, 0.72f);
        np_color sub_col = focused ? rgba_u8(9, 11, 16, 0.72f) : rgba_u8(243, 239, 231, 0.56f);
        np_color ico_col = focused ? rgba_u8(9, 11, 16, 1.0f) : rgba_u8(243, 239, 231, 0.78f);

        float cx = r.x + pad_x;
        float cy = r.y + r.h * 0.5f;

        icon_tex *ic = &app->icon_plug;
        if (it->kind == NP_STRIP_INPUT) ic = it->is_console ? &app->icon_gamepad : &app->icon_plug;
        else if (it->kind == NP_STRIP_ALL_APPS) ic = &app->icon_grid;
        else if (it->kind == NP_STRIP_SETTINGS) ic = &app->icon_gear;

        if (ic->tex) {
            np_gl_draw_tex(gl, ic->tex, (np_rect){ cx, cy - icon_sz * 0.5f, icon_sz, icon_sz }, ico_col);
        }
        cx += icon_sz + item_gap;

        if (it->kind == NP_STRIP_INPUT && it->connected) {
            np_color dot_col = focused ? rgba_u8(20, 158, 82, 1.0f) : rgba_u8(95, 211, 138, 1.0f);
            np_gl_draw_rounded_rect(gl, (np_rect){ cx, cy - dot_sz * 0.5f, dot_sz, dot_sz },
                                    dot_sz * 0.5f, dot_col, dot_col, 0.0f, rgba_u8(0, 0, 0, 0.0f));
            cx += dot_sz + item_gap;
        }

        float lbl_w = 0.0f, lbl_h = 0.0f;
        np_fonts_measure(app->fonts, NP_FONT_REGULAR, strip_px, 0.02f, false, it->label, &lbl_w, &lbl_h);
        np_fonts_draw(app->fonts, gl, NP_FONT_REGULAR, strip_px, 0.02f, false,
                      it->label, cx, cy - lbl_h * 0.5f, 0.0f, txt_col);
        cx += lbl_w;

        if (it->sublabel[0]) {
            char sub[48];
            snprintf(sub, sizeof(sub), "\xc2\xb7 %s", it->sublabel);
            float sub_h = 0.0f;
            np_fonts_measure(app->fonts, NP_FONT_REGULAR, sub_px, 0.02f, false, sub, NULL, &sub_h);
            np_fonts_draw(app->fonts, gl, NP_FONT_REGULAR, sub_px, 0.02f, false,
                          sub, cx + item_gap, cy - sub_h * 0.5f, 0.0f, sub_col);
        }
    }

    /* Borderless Italian date + HH:MM clock right */
    {
        int time_px = (int)lroundf(1.48f * vw);
        int date_px = (int)lroundf(1.05f * vw);
        float time_w = 0.0f, time_h = 0.0f, date_h = 0.0f;
        np_fonts_measure(app->fonts, NP_FONT_REGULAR, time_px, 0.02f, false, app->clock_time, &time_w, &time_h);
        np_fonts_measure(app->fonts, NP_FONT_REGULAR, date_px, 0.025f, false, app->clock_date, NULL, &date_h);

        float right_x = app->layout.lower_right_x;
        float cy = app->layout.lower_center_y;
        np_fonts_draw(app->fonts, gl, NP_FONT_REGULAR, time_px, 0.02f, false,
                      app->clock_time, right_x, cy - time_h * 0.5f, 1.0f, rgba_u8(246, 243, 237, 1.0f));
        np_fonts_draw(app->fonts, gl, NP_FONT_REGULAR, date_px, 0.025f, false,
                      app->clock_date, right_x - time_w - 1.15f * vw, cy - date_h * 0.45f, 1.0f,
                      rgba_u8(243, 239, 231, 0.54f));
    }

    /* 8. Lazy 4-column All Apps Drawer Overlay */
    if (app->drawer_open) {
        np_gl_draw_rounded_rect(gl, app->layout.screen, 0.0f,
                                rgba_u8(5, 7, 12, 0.96f), rgba_u8(5, 7, 12, 0.96f),
                                0.0f, rgba_u8(0, 0, 0, 0.0f));

        float head_x = 4.5f * vw;
        float head_y = 5.5f * vh;
        float head_r = (float)app->width - 4.5f * vw;
        int h2_px = (int)lroundf(2.3f * vw);
        np_fonts_draw(app->fonts, gl, NP_FONT_LIGHT, h2_px, 0.14f, true,
                      "Tutte le app", head_x, head_y, 0.0f, rgba_u8(243, 239, 231, 1.0f));

        int hint_px = (int)lroundf(1.1f * vw);
        float chiudi_w = 0.0f;
        np_fonts_measure(app->fonts, NP_FONT_REGULAR, hint_px, 0.12f, true, "Chiudi", &chiudi_w, NULL);
        np_fonts_draw(app->fonts, gl, NP_FONT_REGULAR, hint_px, 0.12f, true,
                      "Chiudi", head_r, head_y + (float)h2_px * 0.35f, 1.0f, rgba_u8(243, 239, 231, 0.52f));
        np_fonts_draw(app->fonts, gl, NP_FONT_MEDIUM, (int)lroundf(0.95f * vw), 0.12f, true,
                      "Indietro", head_r - chiudi_w - 0.65f * vw, head_y + (float)h2_px * 0.42f, 1.0f,
                      rgba_u8(243, 239, 231, 1.0f));

        /* Header divider line */
        np_gl_draw_rounded_rect(gl, (np_rect){ head_x, app->layout.drawer_grid.y - 2.4f * vh,
                                               head_r - head_x, 1.0f },
                                0.0f, rgba_u8(255, 255, 255, 0.14f), rgba_u8(255, 255, 255, 0.14f),
                                0.0f, rgba_u8(0, 0, 0, 0.0f));

        np_gl_push_scissor(gl, app->layout.drawer_grid);
        float col_step = app->layout.drawer_tile_w + app->layout.drawer_gap;
        float row_step = app->layout.drawer_tile_h + app->layout.drawer_gap;
        float icon_box_sz = 4.1f * vw;
        int tile_title_px = (int)lroundf(1.3f * vw);
        int init_px = (int)lroundf(1.6f * vw);

        for (int i = 0; i < app->all_apps_count; i++) {
            int col = i % NP_DRAWER_COLS;
            int row = i / NP_DRAWER_COLS;
            np_rect tr = {
                app->layout.drawer_grid.x + (float)col * col_step,
                app->layout.drawer_grid.y + (float)row * row_step - app->drawer_scroll_y,
                app->layout.drawer_tile_w,
                app->layout.drawer_tile_h
            };
            if (tr.y + tr.h < app->layout.drawer_grid.y || tr.y > app->layout.drawer_grid.y + app->layout.drawer_grid.h) {
                continue;
            }

            bool focused = (app->focus.zone == NP_ZONE_DRAWER && app->focus.index == i);
            np_color fill = focused ? rgba_u8(255, 255, 255, 0.11f) : rgba_u8(255, 255, 255, 0.045f);
            np_color bdr = focused ? rgba_u8(255, 255, 255, 0.92f) : rgba_u8(255, 255, 255, 0.10f);
            float bw = focused ? 2.0f : 1.0f;

            np_gl_draw_rounded_rect(gl, tr, app->layout.drawer_tile_radius, fill, fill, bw, bdr);

            const np_app_entry *ae = &app->all_apps[i];
            np_rect ib = {
                tr.x + 1.4f * vw,
                tr.y + (tr.h - icon_box_sz) * 0.5f,
                icon_box_sz,
                icon_box_sz
            };
            np_gl_draw_rounded_rect(gl, ib, 0.8f * vw, ae->parsed_color, ae->parsed_color,
                                    0.0f, rgba_u8(0, 0, 0, 0.0f));

            /* Lazy-load visible app icon once */
            if (!app->drawer_icons[i].attempted && ae->icon[0]) {
                app->drawer_icons[i].attempted = true;
                const char *ipath = (strncmp(ae->icon, "file://", 7) == 0) ? (ae->icon + 7) : ae->icon;
                np_image img;
                if (np_image_load(ipath, &img)) {
                    app->drawer_icons[i].tex = np_gl_upload_rgba(img.rgba, img.width, img.height);
                    np_image_free(&img);
                }
            }

            if (app->drawer_icons[i].tex) {
                np_gl_draw_tex(gl, app->drawer_icons[i].tex, ib, rgba_u8(255, 255, 255, 1.0f));
            } else {
                char inits[4];
                np_initials_for(ae->title[0] ? ae->title : ae->id, inits);
                float ih = 0.0f;
                np_fonts_measure(app->fonts, NP_FONT_MEDIUM, init_px, 0.0f, true, inits, NULL, &ih);
                np_fonts_draw(app->fonts, gl, NP_FONT_MEDIUM, init_px, 0.0f, true,
                              inits, ib.x + ib.w * 0.5f, ib.y + (ib.h - ih) * 0.5f, 0.5f,
                              rgba_u8(255, 255, 255, 1.0f));
            }

            float tx = ib.x + ib.w + 1.2f * vw;
            float tmax = (tr.x + tr.w) - tx - 1.0f * vw;
            np_fonts_draw_wrapped(app->fonts, gl, NP_FONT_REGULAR, tile_title_px, 0.0f, false,
                                  ae->title[0] ? ae->title : ae->id,
                                  tx, tr.y + tr.h * 0.5f - (float)tile_title_px * 0.65f,
                                  tmax, 1.2f, 2, 0.0f,
                                  focused ? rgba_u8(255, 255, 255, 1.0f) : rgba_u8(243, 239, 231, 0.78f));
        }
        np_gl_pop_scissor(gl);
    }

    /* 9. Subtle top-center toast */
    if (app->toast_text[0] && now < app->toast_until_ms) {
        int t_px = (int)lroundf(1.1f * vw);
        float tw = 0.0f, th = 0.0f;
        np_fonts_measure(app->fonts, NP_FONT_REGULAR, t_px, 0.04f, false, app->toast_text, &tw, &th);
        float px = 1.5f * vw;
        float py = 0.65f * vw;
        np_rect tr = {
            ((float)app->width - (tw + px * 2.0f)) * 0.5f,
            4.4f * vh,
            tw + px * 2.0f,
            th + py * 2.0f
        };
        np_gl_draw_rounded_rect(gl, tr, tr.h * 0.5f,
                                rgba_u8(8, 10, 16, 0.88f), rgba_u8(8, 10, 16, 0.88f),
                                1.0f, rgba_u8(255, 255, 255, 0.18f));
        np_fonts_draw(app->fonts, gl, NP_FONT_REGULAR, t_px, 0.04f, false,
                      app->toast_text, tr.x + px, tr.y + py, 0.0f, rgba_u8(243, 239, 231, 1.0f));
    }

    SDL_GL_SwapWindow(app->win);
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    app_ctx app;
    memset(&app, 0, sizeof(app));
    app.running = true;
    app.focus = (np_focus){ NP_ZONE_BLADES, NP_APP_NETFLIX };
    app.saved_main_focus = (np_focus){ NP_ZONE_STRIP, 3 };
    app.active_accent_idx = NP_APP_NETFLIX;

    /* Resolve asset dir relative to executable (so webOS launch from any cwd works) */
    char *base_path = SDL_GetBasePath();
    if (base_path) {
        snprintf(app.asset_dir, sizeof(app.asset_dir), "%sassets", base_path);
        SDL_free(base_path);
    } else {
        snprintf(app.asset_dir, sizeof(app.asset_dir), "assets");
    }
    snprintf(app.cache_dir, sizeof(app.cache_dir), "%s/cache", app.asset_dir);
    snprintf(app.app_catalog_path, sizeof(app.app_catalog_path), "%s/catalog.json", app.cache_dir);

    const char *env_cat = getenv("NP_CATALOG_PATH");
    snprintf(app.catalog_path, sizeof(app.catalog_path), "%s",
             (env_cat && env_cat[0]) ? env_cat : NP_DEFAULT_CATALOG_PATH);

    /* webOS Back key policy: deliver Back to app instead of exiting Home */
    setenv("SDL_WEBOS_ACCESS_POLICY_KEYS_BACK", "true", 1);
    SDL_SetHint("SDL_WEBOS_ACCESS_POLICY_KEYS_BACK", "true");

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        fprintf(stderr, "[webosinc] SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    np_image_init();

#ifdef NP_PLATFORM_WEBOS
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    app.width = 1920;
    app.height = 1080;
    Uint32 win_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_SHOWN;
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    app.width = 1280;
    app.height = 720;
    Uint32 win_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN;
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);

    app.win = SDL_CreateWindow("webOS in C",
                               SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               app.width, app.height, win_flags);
    if (!app.win) {
        fprintf(stderr, "[webosinc] SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    app.gl_ctx = SDL_GL_CreateContext(app.win);
    if (!app.gl_ctx) {
        fprintf(stderr, "[webosinc] SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(app.win);
        SDL_Quit();
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    SDL_GL_GetDrawableSize(app.win, &app.width, &app.height);

    app.gl = np_gl_create(app.width, app.height);
    app.fonts = np_fonts_create(app.asset_dir);
    app.luna = np_luna_create();

    /* Load pre-rasterized brand & dock icons */
    for (int i = 0; i < NP_APP_COUNT; i++) {
        load_icon_file(&app, np_get_app_theme(i)->icon_name, &app.app_icons[i]);
    }
    load_icon_file(&app, "gamepad", &app.icon_gamepad);
    load_icon_file(&app, "plug", &app.icon_plug);
    load_icon_file(&app, "grid", &app.icon_grid);
    load_icon_file(&app, "gear", &app.icon_gear);

    /* Frame-1 instant cold start: prefer jailed $APPDIR/assets/cache/catalog.json,
       then fall back to NP_CATALOG_PATH (/var/lib/webosbrew/webosinc-cache/catalog.json). */
    np_init_default_tv_state(&app.tv_state);
    if (!np_load_catalog_file_in(app.app_catalog_path, app.cache_dir, true, &app.catalog)) {
        np_load_catalog_file_in(app.catalog_path, app.cache_dir, true, &app.catalog);
    }
    refresh_clock(&app);
    rebuild_state_views(&app, true);

    /* Kick off async Luna refreshes without blocking frame 1 */
    app.state_retries_left = 3;
    app.backdrop_retries_left = 3;
    refresh_state_if_due(&app, true);
    np_luna_request_backdrops(app.luna, false);

    uint32_t prev_ticks = SDL_GetTicks();
    while (app.running) {
        SDL_Event ev;
        bool has_ev = app.is_hidden ? (SDL_WaitEventTimeout(&ev, 80) != 0) : (SDL_PollEvent(&ev) != 0);
        while (has_ev) {
            if (ev.type == SDL_QUIT) {
                app.running = false;
            } else if (ev.type == SDL_KEYDOWN) {
                app.is_hidden = false;
#ifdef NP_PLATFORM_WEBOS
                const np_webos_keyboard_event *wke = (const np_webos_keyboard_event *)&ev;
                handle_keydown(&app, wke->keysym.sym, wke->keysym.scancode);
#else
                handle_keydown(&app, ev.key.keysym.sym, ev.key.keysym.scancode);
#endif
            } else if (ev.type == SDL_MOUSEMOTION) {
                handle_pointer(&app, (float)ev.motion.x, (float)ev.motion.y, false);
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                app.is_hidden = false;
                handle_pointer(&app, (float)ev.button.x, (float)ev.button.y, true);
            } else if (ev.type == SDL_WINDOWEVENT) {
                if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                    SDL_GL_GetDrawableSize(app.win, &app.width, &app.height);
                    np_gl_resize(app.gl, app.width, app.height);
                    np_compute_layout(app.width, app.height, app.blade_count, &app.layout);
                    measure_strip_layout(&app);
                    set_focus(&app, app.focus, false);
                } else if (ev.window.event == SDL_WINDOWEVENT_HIDDEN ||
                           ev.window.event == SDL_WINDOWEVENT_MINIMIZED) {
                    app.is_hidden = true;
                } else if (ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED ||
                           ev.window.event == SDL_WINDOWEVENT_SHOWN ||
                           ev.window.event == SDL_WINDOWEVENT_RESTORED ||
                           ev.window.event == SDL_WINDOWEVENT_EXPOSED) {
                    app.is_hidden = false;
                    if (app.drawer_open) close_drawer(&app);
                    refresh_clock(&app);
                    refresh_state_if_due(&app, false);
                }
            } else if (ev.type == SDL_APP_DIDENTERBACKGROUND) {
                app.is_hidden = true;
            } else if (ev.type == SDL_APP_WILLENTERFOREGROUND ||
                       ev.type == SDL_APP_DIDENTERFOREGROUND) {
                app.is_hidden = false;
                if (app.drawer_open) close_drawer(&app);
                refresh_clock(&app);
                refresh_state_if_due(&app, false);
            }
            has_ev = (SDL_PollEvent(&ev) != 0);
        }

        uint32_t now = SDL_GetTicks();
        float dt = (float)(now - prev_ticks) / 1000.0f;
        if (dt > 0.1f) dt = 0.1f;
        prev_ticks = now;

        refresh_clock(&app);
        poll_luna_results(&app);
        if (app.state_retry_at_ms && now >= app.state_retry_at_ms) {
            app.state_retry_at_ms = 0;
            np_luna_request_state(app.luna);
        }
        if (app.backdrop_retry_at_ms && now >= app.backdrop_retry_at_ms) {
            app.backdrop_retry_at_ms = 0;
            np_luna_request_backdrops(app.luna, false);
        }

        if (app.is_hidden) {
            continue;
        }

        cursor_update(&app.tile_cursor, now);
        cursor_update(&app.strip_cursor, now);

        /* Debounced backdrop switch */
        if (app.backdrop_pending && now >= app.backdrop_due_ms) {
            app.backdrop_pending = false;
            if (app.focus.zone == NP_ZONE_BLADES && app.focus.index >= 0 && app.focus.index < app.blade_count) {
                int app_idx = app.blades[app.focus.index].theme_index;
                const np_show *show = np_pick_backdrop(&app.catalog, app_idx, app.cycle_idx[app_idx]);
                apply_backdrop_show(&app, show, app_idx, false);
                app.last_cycle_ms = now;
            }
        }

        /* 22s idle backdrop cycle */
        if (!app.drawer_open && app.focus.zone == NP_ZONE_BLADES &&
            (now - app.last_cycle_ms) >= NP_IDLE_CYCLE_MS) {
            app.last_cycle_ms = now;
            int app_idx = app.blades[app.focus.index].theme_index;
            if (app.catalog.count[app_idx] > 1) {
                app.cycle_idx[app_idx] = (app.cycle_idx[app_idx] + 1) % app.catalog.count[app_idx];
                const np_show *show = np_pick_backdrop(&app.catalog, app_idx, app.cycle_idx[app_idx]);
                apply_backdrop_show(&app, show, app_idx, false);
            }
        }

        render_frame(&app, dt, now);
    }

    free_drawer_icons(&app);
    for (int i = 0; i < NP_APP_COUNT; i++) np_gl_delete_tex(app.app_icons[i].tex);
    np_gl_delete_tex(app.icon_gamepad.tex);
    np_gl_delete_tex(app.icon_plug.tex);
    np_gl_delete_tex(app.icon_grid.tex);
    np_gl_delete_tex(app.icon_gear.tex);
    np_gl_delete_tex(app.bg[0].tex);
    np_gl_delete_tex(app.bg[1].tex);

    np_luna_destroy(app.luna);
    np_fonts_destroy(app.fonts);
    np_gl_destroy(app.gl);
    SDL_GL_DeleteContext(app.gl_ctx);
    SDL_DestroyWindow(app.win);
    np_image_quit();
    SDL_Quit();
    return 0;
}
