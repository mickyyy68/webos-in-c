#ifndef NP_STATE_H
#define NP_STATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define NP_MAX_BLADES        8
#define NP_MAX_STRIP_ITEMS   6
#define NP_MAX_INPUTS        8
#define NP_MAX_APPS          256
#define NP_MAX_INSTALLED_IDS 512
#define NP_MAX_SHOWS_PER_APP 8
#define NP_DRAWER_COLS       4

#define NP_DEFAULT_CACHE_DIR    "/var/lib/webosbrew/webosinc-cache"
#define NP_DEFAULT_CATALOG_PATH "/var/lib/webosbrew/webosinc-cache/catalog.json"

typedef struct {
    float r, g, b, a;
} np_color;

typedef struct {
    float x, y, w, h;
} np_rect;

typedef enum {
    NP_APP_LIVETV = 0,
    NP_APP_PRIME,
    NP_APP_NETFLIX,
    NP_APP_DISNEY,
    NP_APP_YOUTUBE,
    NP_APP_MEDIASET,
    NP_APP_RAIPLAY,
    NP_APP_SPOTIFY,
    NP_APP_COUNT
} np_app_index;

typedef struct {
    const char *key;
    const char *title;
    const char *default_id;
    const char *store_query;
    const char *icon_name;
    np_color accent;
    np_color dim_top;
    np_color dim_bot;
    np_color hi_top;
    np_color hi_bot;
    float icon_w_vw;
    float icon_h_vw;
} np_app_theme;

typedef struct {
    char key[16];
    char title[48];
    char app_id[96];
    char store_query[48];
    bool installed;
    int theme_index;
} np_blade;

typedef enum {
    NP_STRIP_INPUT = 0,
    NP_STRIP_ALL_APPS,
    NP_STRIP_SETTINGS
} np_strip_kind;

typedef struct {
    np_strip_kind kind;
    char key[32];
    char app_id[96];
    char label[48];
    char sublabel[32];
    bool connected;
    bool is_console;
} np_strip_item;

typedef struct {
    char id[96];
    char title[96];
    char icon[256];
    char icon_color[16];
    np_color parsed_color;
} np_app_entry;

typedef struct {
    char id[32];
    int port;
    char app_id[96];
    char label[64];
    char friendly_name[64];
    bool connected;
    bool active;
} np_input_entry;

typedef struct {
    int id;
    char title[128];
    char year[16];
    char provider_label[48];
    char local_path[256];
    char remote_url[256];
} np_show;

typedef struct {
    np_show shows[NP_APP_COUNT][NP_MAX_SHOWS_PER_APP];
    int count[NP_APP_COUNT];
    double updated_at;
} np_catalog;

typedef struct {
    char installed_ids[NP_MAX_INSTALLED_IDS][96];
    int installed_count;
    np_input_entry inputs[NP_MAX_INPUTS];
    int input_count;
    np_app_entry apps[NP_MAX_APPS];
    int app_count;
} np_tv_state;

typedef enum {
    NP_ZONE_BLADES = 0,
    NP_ZONE_STRIP,
    NP_ZONE_DRAWER
} np_zone;

typedef enum {
    NP_DIR_LEFT = 0,
    NP_DIR_RIGHT,
    NP_DIR_UP,
    NP_DIR_DOWN
} np_dir;

typedef struct {
    np_zone zone;
    int index;
} np_focus;

typedef struct {
    int blade_count;
    int strip_count;
    int drawer_count;
    int drawer_cols;
} np_nav_dims;

typedef struct {
    np_rect screen;
    np_rect backdrop_stage;
    np_rect fx_glow;
    float room_x, room_y;
    float show_center_x, show_top_y, show_max_w;
    np_rect blade_rects[NP_MAX_BLADES];
    float blade_radius;
    float cursor_pad;
    float cursor_radius;
    float lower_left_x, lower_right_x, lower_center_y;
    np_rect drawer_grid;
    float drawer_gap;
    float drawer_tile_w;
    float drawer_tile_h;
    float drawer_tile_radius;
} np_layout;

const np_app_theme *np_get_app_theme(int theme_index);
int np_app_key_to_index(const char *key);
np_color np_parse_hex_color(const char *hex, np_color fallback);

void np_init_default_tv_state(np_tv_state *st);
bool np_parse_tv_state_json(const char *json, size_t len, np_tv_state *out);

int np_build_blades(const np_tv_state *st, np_blade out[NP_MAX_BLADES]);
int np_build_bottom_strip(const np_tv_state *st, np_strip_item out[NP_MAX_STRIP_ITEMS]);
int np_build_all_apps(const np_tv_state *st, np_app_entry *out, int max_out);

void np_shorten_input_label(const np_input_entry *inp, char *out, size_t out_sz);
bool np_is_console_label(const char *label);
void np_initials_for(const char *title, char out[4]);

np_focus np_move_focus(np_focus cur, np_dir dir, np_nav_dims dims);

void np_format_italian_clock(const struct tm *tm_local, char *time_out, size_t time_sz,
                             char *date_out, size_t date_sz);

bool np_parse_catalog_json(const char *json, size_t len, bool verify_files, np_catalog *out);
bool np_parse_catalog_json_in(const char *json, size_t len, const char *fallback_cache_dir,
                              bool verify_files, np_catalog *out);
bool np_load_catalog_file(const char *path, bool verify_files, np_catalog *out);
bool np_load_catalog_file_in(const char *path, const char *fallback_cache_dir,
                             bool verify_files, np_catalog *out);
const np_show *np_pick_backdrop(const np_catalog *cat, int app_idx, int cycle_idx);

void np_compute_layout(int width, int height, int blade_count, np_layout *out);
float np_ease_out_cubic(float t);

#endif
