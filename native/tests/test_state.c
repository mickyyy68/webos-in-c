#include "../src/np_json.h"
#include "../src/np_state.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

#undef assert
#define assert CHECK

static void test_json_parser(void) {
    const char *sample =
        "{\"ok\":true,\"n\":42.5,\"name\":\"Luned\\u00ec\",\"arr\":[1,\"two\",null,false]}";
    np_json_val *root = np_json_parse(sample, strlen(sample));
    assert(root != NULL);
    assert(root->type == NP_JSON_OBJECT);
    assert(np_json_as_bool(np_json_obj_get(root, "ok"), false) == true);
    assert(fabs(np_json_as_num(np_json_obj_get(root, "n"), 0.0) - 42.5) < 1e-6);
    assert(strcmp(np_json_as_str(np_json_obj_get(root, "name"), ""), "Luned\xc3\xac") == 0);

    const np_json_val *arr = np_json_obj_get(root, "arr");
    assert(arr && arr->type == NP_JSON_ARRAY && arr->u.arr.count == 4);
    assert(strcmp(np_json_as_str(arr->u.arr.items[1], ""), "two") == 0);
    assert(arr->u.arr.items[2]->type == NP_JSON_NULL);
    assert(np_json_as_bool(arr->u.arr.items[3], true) == false);
    np_json_free(root);

    /* Malformed JSON returns NULL cleanly */
    assert(np_json_parse("{bad", 4) == NULL);
    printf("  [PASS] test_json_parser\n");
}

static void test_blades_and_installed_resolution(void) {
    const char *state_json =
        "{"
        "\"returnValue\":true,"
        "\"installedIds\":[\"com.webos.app.livetv\",\"com.amazon.alexa\",\"com.amazon.ignition\",\"netflix\",\"youtube.leanback.v4\",\"it.rainet.raiplay\",\"spotify-beehive\"],"
        "\"inputs\":[],"
        "\"apps\":[]"
        "}";
    np_tv_state st;
    assert(np_parse_tv_state_json(state_json, strlen(state_json), &st));

    np_blade blades[NP_MAX_BLADES];
    int n = np_build_blades(&st, blades);
    assert(n == 8);
    assert(strcmp(blades[0].key, "livetv") == 0 && blades[0].installed);
    /* Prime must pick com.amazon.ignition and skip com.amazon.alexa */
    assert(strcmp(blades[1].key, "prime") == 0 && blades[1].installed);
    assert(strcmp(blades[1].app_id, "com.amazon.ignition") == 0);
    assert(strcmp(blades[2].key, "netflix") == 0 && blades[2].installed);
    /* Disney not installed -> defaultId + installed=false */
    assert(strcmp(blades[3].key, "disney") == 0 && !blades[3].installed);
    assert(strcmp(blades[3].app_id, "com.disney.disneyplus-prod") == 0);
    assert(strcmp(blades[4].key, "youtube") == 0 && blades[4].installed);
    assert(strcmp(blades[5].key, "mediaset") == 0 && !blades[5].installed);
    assert(strcmp(blades[5].app_id, "it.mediaset.infinity") == 0);
    assert(strcmp(blades[6].key, "raiplay") == 0 && blades[6].installed);
    assert(strcmp(blades[6].app_id, "it.rainet.raiplay") == 0);
    assert(strcmp(blades[7].key, "spotify") == 0 && blades[7].installed);
    assert(strcmp(blades[7].app_id, "spotify-beehive") == 0);
    printf("  [PASS] test_blades_and_installed_resolution\n");
}

static void test_bottom_strip_and_inputs(void) {
    const char *state_json =
        "{"
        "\"returnValue\":true,"
        "\"installedIds\":[],"
        "\"inputs\":["
        "  {\"id\":\"HDMI_1\",\"port\":1,\"appId\":\"com.webos.app.hdmi1\",\"label\":\"HDMI 1\",\"friendlyName\":\"HDMI 1\",\"connected\":false},"
        "  {\"id\":\"HDMI_2\",\"port\":2,\"appId\":\"com.webos.app.hdmi2\",\"label\":\"HDMI 2\",\"friendlyName\":\"HDMI 2\",\"connected\":false},"
        "  {\"id\":\"HDMI_3\",\"port\":3,\"appId\":\"com.webos.app.hdmi3\",\"label\":\"HDMI 3\",\"friendlyName\":\"PlayStation 5\",\"connected\":true}"
        "],"
        "\"apps\":[]"
        "}";
    np_tv_state st;
    assert(np_parse_tv_state_json(state_json, strlen(state_json), &st));

    np_strip_item strip[NP_MAX_STRIP_ITEMS];
    int n = np_build_bottom_strip(&st, strip);
    assert(n == 5);
    /* Connected PS5 on HDMI 3 sorts first */
    assert(strip[0].kind == NP_STRIP_INPUT);
    assert(strcmp(strip[0].label, "PS5") == 0);
    assert(strcmp(strip[0].sublabel, "HDMI 3") == 0);
    assert(strip[0].connected == true);
    assert(strip[0].is_console == true);

    assert(strcmp(strip[1].label, "HDMI 1") == 0 && strip[1].sublabel[0] == '\0');
    assert(strcmp(strip[2].label, "HDMI 2") == 0 && strip[2].sublabel[0] == '\0');
    assert(strip[3].kind == NP_STRIP_ALL_APPS && strcmp(strip[3].label, "Tutte le app") == 0);
    assert(strip[4].kind == NP_STRIP_SETTINGS && strcmp(strip[4].label, "Impostazioni") == 0);
    printf("  [PASS] test_bottom_strip_and_inputs\n");
}

static void test_all_apps_filtering_and_sort(void) {
    const char *state_json =
        "{"
        "\"returnValue\":true,"
        "\"apps\":["
        "  {\"id\":\"com.webosinc.launcher\",\"title\":\"webOS in C\"},"
        "  {\"id\":\"com.webos.app.hdmi1\",\"title\":\"HDMI 1\"},"
        "  {\"id\":\"youtube.leanback.v4\",\"title\":\"YouTube\"},"
        "  {\"id\":\"apple.tv\",\"title\":\"Apple TV\"}"
        "]"
        "}";
    np_tv_state st;
    assert(np_parse_tv_state_json(state_json, strlen(state_json), &st));

    np_app_entry apps[16];
    int n = np_build_all_apps(&st, apps, 16);
    assert(n == 2);
    assert(strcmp(apps[0].id, "apple.tv") == 0);
    assert(strcmp(apps[1].id, "youtube.leanback.v4") == 0);
    printf("  [PASS] test_all_apps_filtering_and_sort\n");
}

static void test_navigation(void) {
    np_nav_dims dims = { .blade_count = 5, .strip_count = 5, .drawer_count = 10, .drawer_cols = 4 };

    /* Blades left/right clamping */
    np_focus f = { NP_ZONE_BLADES, 2 };
    f = np_move_focus(f, NP_DIR_LEFT, dims);
    assert(f.zone == NP_ZONE_BLADES && f.index == 1);
    f = np_move_focus((np_focus){ NP_ZONE_BLADES, 0 }, NP_DIR_LEFT, dims);
    assert(f.zone == NP_ZONE_BLADES && f.index == 0);
    f = np_move_focus((np_focus){ NP_ZONE_BLADES, 4 }, NP_DIR_RIGHT, dims);
    assert(f.zone == NP_ZONE_BLADES && f.index == 4);

    /* Blades -> Strip -> Blades */
    f = np_move_focus((np_focus){ NP_ZONE_BLADES, 2 }, NP_DIR_DOWN, dims);
    assert(f.zone == NP_ZONE_STRIP && f.index == 2);
    f = np_move_focus((np_focus){ NP_ZONE_STRIP, 4 }, NP_DIR_UP, dims);
    assert(f.zone == NP_ZONE_BLADES && f.index == 4);

    /* Drawer 4-column grid with partial last row (10 items: rows 0..3, 4..7, 8..9) */
    f = np_move_focus((np_focus){ NP_ZONE_DRAWER, 7 }, NP_DIR_DOWN, dims);
    assert(f.zone == NP_ZONE_DRAWER && f.index == 9); /* Clamped to last item on last row */
    f = np_move_focus((np_focus){ NP_ZONE_DRAWER, 9 }, NP_DIR_DOWN, dims);
    assert(f.zone == NP_ZONE_DRAWER && f.index == 9); /* Already on last row */
    f = np_move_focus((np_focus){ NP_ZONE_DRAWER, 5 }, NP_DIR_UP, dims);
    assert(f.zone == NP_ZONE_DRAWER && f.index == 1);
    printf("  [PASS] test_navigation\n");
}

static void test_italian_clock(void) {
    struct tm t;
    memset(&t, 0, sizeof(t));
    t.tm_hour = 9;
    t.tm_min = 5;
    t.tm_wday = 1; /* Lunedì */
    t.tm_mday = 8;
    t.tm_mon = 11; /* dicembre */

    char tbuf[16], dbuf[64];
    np_format_italian_clock(&t, tbuf, sizeof(tbuf), dbuf, sizeof(dbuf));
    assert(strcmp(tbuf, "09:05") == 0);
    assert(strcmp(dbuf, "Luned\xc3\xac, 8 dicembre") == 0);
    printf("  [PASS] test_italian_clock\n");
}

static void test_catalog_and_layout(void) {
    const char *cat_json =
        "{"
        "\"updatedAt\":1796745737184,"
        "\"providers\":{"
        "  \"netflix\":["
        "    {\"id\":66732,\"title\":\"Stranger Things\",\"year\":\"2016\",\"providerLabel\":\"Netflix\",\"localPath\":\"/tmp/a.jpg\"},"
        "    {\"id\":69740,\"title\":\"Ozark\",\"year\":\"2017\",\"providerLabel\":\"Netflix\",\"localPath\":\"/tmp/b.jpg\"}"
        "  ]"
        "}"
        "}";
    np_catalog cat;
    assert(np_parse_catalog_json(cat_json, strlen(cat_json), false, &cat));
    assert(cat.count[NP_APP_NETFLIX] == 2);
    assert(cat.count[NP_APP_LIVETV] == 0);

    const np_show *s0 = np_pick_backdrop(&cat, NP_APP_NETFLIX, 0);
    const np_show *s1 = np_pick_backdrop(&cat, NP_APP_NETFLIX, 1);
    const np_show *s2 = np_pick_backdrop(&cat, NP_APP_NETFLIX, 2);
    assert(s0 && strcmp(s0->title, "Stranger Things") == 0);
    assert(s1 && strcmp(s1->title, "Ozark") == 0);
    assert(s2 == s0); /* wraps cleanly */
    assert(np_pick_backdrop(&cat, NP_APP_LIVETV, 0) == NULL);

    np_layout lay;
    np_compute_layout(1920, 1080, 8, &lay);
    assert(fabsf(lay.backdrop_stage.h - (1080.0f - 18.0f * 10.8f)) < 0.5f);
    /* 8 compact cards are horizontally centered with comfortable margins */
    float left_margin = lay.blade_rects[0].x;
    float right_margin = 1920.0f - (lay.blade_rects[7].x + lay.blade_rects[7].w);
    assert(fabsf(left_margin - right_margin) < 0.5f);
    assert(left_margin > 120.0f);
    assert(lay.drawer_tile_w > 350.0f && lay.drawer_tile_h > 150.0f);

    /* Jailed fallback cache_dir resolution when localPath is outside sandbox */
    const char *tmp_dir = "/tmp/np_test_cache";
    assert(system("mkdir -p /tmp/np_test_cache") == 0);
    FILE *fp = fopen("/tmp/np_test_cache/show-66732.jpg", "wb");
    assert(fp != NULL);
    fputs("jpegbytes", fp);
    fclose(fp);

    const char *jailed_json =
        "{"
        "\"updatedAt\":1796745737184,"
        "\"providers\":{"
        "  \"netflix\":["
        "    {\"id\":66732,\"title\":\"Stranger Things\",\"year\":\"2016\",\"providerLabel\":\"Netflix\","
        "     \"localPath\":\"/nonexistent/outside/jail/show-66732.jpg\",\"imageUrl\":\"assets/cache/show-66732.jpg\"}"
        "  ]"
        "}"
        "}";
    np_catalog jailed_cat;
    assert(np_parse_catalog_json_in(jailed_json, strlen(jailed_json), tmp_dir, true, &jailed_cat));
    assert(jailed_cat.count[NP_APP_NETFLIX] == 1);
    assert(strcmp(jailed_cat.shows[NP_APP_NETFLIX][0].local_path, "/tmp/np_test_cache/show-66732.jpg") == 0);
    remove("/tmp/np_test_cache/show-66732.jpg");

    printf("  [PASS] test_catalog_and_layout\n");
}

int main(void) {
    printf("Running webos-in-c native unit tests...\n");
    test_json_parser();
    test_blades_and_installed_resolution();
    test_bottom_strip_and_inputs();
    test_all_apps_filtering_and_sort();
    test_navigation();
    test_italian_clock();
    test_catalog_and_layout();
    printf("All native unit tests passed.\n");
    return 0;
}
