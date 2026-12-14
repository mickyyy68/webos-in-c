#include "np_state.h"
#include "np_json.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char *DAYS_IT[7] = {
    "Domenica", "Luned\xc3\xac", "Marted\xc3\xac", "Mercoled\xc3\xac",
    "Gioved\xc3\xac", "Venerd\xc3\xac", "Sabato"
};

static const char *MONTHS_IT[12] = {
    "gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno",
    "luglio", "agosto", "settembre", "ottobre", "novembre", "dicembre"
};

#define HEX_RGBA(r, g, b) { (r) / 255.0f, (g) / 255.0f, (b) / 255.0f, 1.0f }

static const np_app_theme APP_THEMES[NP_APP_COUNT] = {
    {
        .key = "livetv",
        .title = "Canali TV",
        .default_id = "com.webos.app.livetv",
        .store_query = "",
        .icon_name = "livetv",
        .accent  = HEX_RGBA(77, 225, 200),
        .dim_top = HEX_RGBA(13, 84, 72),
        .dim_bot = HEX_RGBA(7, 51, 44),
        .hi_top  = HEX_RGBA(22, 156, 133),
        .hi_bot  = HEX_RGBA(12, 99, 84),
        .icon_w_vw = 2.25f,
        .icon_h_vw = 1.90f
    },
    {
        .key = "prime",
        .title = "Prime Video",
        .default_id = "amazon",
        .store_query = "Prime Video",
        .icon_name = "prime",
        .accent  = HEX_RGBA(56, 182, 255),
        .dim_top = HEX_RGBA(8, 83, 128),
        .dim_bot = HEX_RGBA(4, 50, 82),
        .hi_top  = HEX_RGBA(0, 155, 230),
        .hi_bot  = HEX_RGBA(0, 93, 158),
        .icon_w_vw = 4.00f,
        .icon_h_vw = 1.68f
    },
    {
        .key = "netflix",
        .title = "Netflix",
        .default_id = "netflix",
        .store_query = "Netflix",
        .icon_name = "netflix",
        .accent  = HEX_RGBA(229, 9, 20),
        .dim_top = HEX_RGBA(122, 10, 16),
        .dim_bot = HEX_RGBA(74, 4, 8),
        .hi_top  = HEX_RGBA(229, 9, 20),
        .hi_bot  = HEX_RGBA(148, 5, 12),
        .icon_w_vw = 2.08f,
        .icon_h_vw = 3.12f
    },
    {
        .key = "disney",
        .title = "Disney+",
        .default_id = "com.disney.disneyplus-prod",
        .store_query = "Disney+",
        .icon_name = "disney",
        .accent  = HEX_RGBA(107, 154, 255),
        .dim_top = HEX_RGBA(20, 42, 115),
        .dim_bot = HEX_RGBA(10, 23, 69),
        .hi_top  = HEX_RGBA(28, 66, 184),
        .hi_bot  = HEX_RGBA(13, 34, 110),
        .icon_w_vw = 4.90f,
        .icon_h_vw = 2.36f
    },
    {
        .key = "youtube",
        .title = "YouTube",
        .default_id = "youtube.leanback.v4",
        .store_query = "YouTube",
        .icon_name = "youtube",
        .accent  = HEX_RGBA(255, 36, 61),
        .dim_top = HEX_RGBA(135, 14, 29),
        .dim_bot = HEX_RGBA(84, 6, 16),
        .hi_top  = HEX_RGBA(245, 27, 50),
        .hi_bot  = HEX_RGBA(163, 8, 26),
        .icon_w_vw = 3.10f,
        .icon_h_vw = 2.20f
    },
    {
        .key = "mediaset",
        .title = "Mediaset Infinity",
        .default_id = "it.mediaset.infinity",
        .store_query = "Mediaset Infinity",
        .icon_name = "mediaset",
        .accent  = HEX_RGBA(122, 136, 255),
        .dim_top = HEX_RGBA(36, 41, 117),
        .dim_bot = HEX_RGBA(20, 23, 71),
        .hi_top  = HEX_RGBA(59, 70, 196),
        .hi_bot  = HEX_RGBA(34, 40, 130),
        .icon_w_vw = 3.30f,
        .icon_h_vw = 1.55f
    },
    {
        .key = "raiplay",
        .title = "RaiPlay",
        .default_id = "it.rainet.raiplay",
        .store_query = "RaiPlay",
        .icon_name = "raiplay",
        .accent  = HEX_RGBA(77, 166, 255),
        .dim_top = HEX_RGBA(8, 73, 143),
        .dim_bot = HEX_RGBA(4, 43, 87),
        .hi_top  = HEX_RGBA(13, 116, 230),
        .hi_bot  = HEX_RGBA(7, 73, 153),
        .icon_w_vw = 4.70f,
        .icon_h_vw = 1.92f
    },
    {
        .key = "spotify",
        .title = "Spotify",
        .default_id = "spotify-beehive",
        .store_query = "Spotify",
        .icon_name = "spotify",
        .accent  = HEX_RGBA(30, 215, 96),
        .dim_top = HEX_RGBA(15, 97, 45),
        .dim_bot = HEX_RGBA(8, 56, 26),
        .hi_top  = HEX_RGBA(29, 185, 84),
        .hi_bot  = HEX_RGBA(17, 128, 56),
        .icon_w_vw = 2.95f,
        .icon_h_vw = 2.95f
    }
};

static void copy_str(char *dst, size_t dst_sz, const char *src) {
    if (!dst || dst_sz == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= dst_sz) n = dst_sz - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static bool ci_contains(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return false;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

static bool ci_starts_with(const char *s, const char *prefix) {
    if (!s || !prefix) return false;
    while (*prefix) {
        if (!*s || tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return false;
        s++;
        prefix++;
    }
    return true;
}

static int ci_strcmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static bool file_exists_nonempty(const char *path) {
    if (!path || !path[0]) return false;
    struct stat st;
    return (stat(path, &st) == 0 && st.st_size > 0);
}

const np_app_theme *np_get_app_theme(int theme_index) {
    if (theme_index < 0 || theme_index >= NP_APP_COUNT) {
        return &APP_THEMES[NP_APP_NETFLIX];
    }
    return &APP_THEMES[theme_index];
}

int np_app_key_to_index(const char *key) {
    if (!key) return -1;
    for (int i = 0; i < NP_APP_COUNT; i++) {
        if (strcmp(APP_THEMES[i].key, key) == 0) return i;
    }
    return -1;
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

np_color np_parse_hex_color(const char *hex, np_color fallback) {
    if (!hex || hex[0] != '#') return fallback;
    size_t len = strlen(hex);
    if (len == 7) {
        int r1 = hex_val(hex[1]), r2 = hex_val(hex[2]);
        int g1 = hex_val(hex[3]), g2 = hex_val(hex[4]);
        int b1 = hex_val(hex[5]), b2 = hex_val(hex[6]);
        if (r1 < 0 || r2 < 0 || g1 < 0 || g2 < 0 || b1 < 0 || b2 < 0) return fallback;
        np_color c = {
            ((r1 << 4) | r2) / 255.0f,
            ((g1 << 4) | g2) / 255.0f,
            ((b1 << 4) | b2) / 255.0f,
            1.0f
        };
        return c;
    }
    if (len == 4) {
        int r = hex_val(hex[1]), g = hex_val(hex[2]), b = hex_val(hex[3]);
        if (r < 0 || g < 0 || b < 0) return fallback;
        np_color c = {
            ((r << 4) | r) / 255.0f,
            ((g << 4) | g) / 255.0f,
            ((b << 4) | b) / 255.0f,
            1.0f
        };
        return c;
    }
    return fallback;
}

void np_init_default_tv_state(np_tv_state *st) {
    memset(st, 0, sizeof(*st));
    static const char *defaults[6] = {
        "com.webos.app.livetv",
        "amazon",
        "netflix",
        "com.disney.disneyplus-prod",
        "youtube.leanback.v4",
        "it.rainet.raiplay"
    };
    for (int i = 0; i < 6; i++) {
        copy_str(st->installed_ids[i], sizeof(st->installed_ids[i]), defaults[i]);
    }
    st->installed_count = 6;
}

bool np_parse_tv_state_json(const char *json, size_t len, np_tv_state *out) {
    if (!json || !out) return false;
    np_json_val *root = np_json_parse(json, len);
    if (!root || root->type != NP_JSON_OBJECT) {
        np_json_free(root);
        return false;
    }

    const np_json_val *rv = np_json_obj_get(root, "returnValue");
    if (rv && rv->type == NP_JSON_BOOL && !rv->u.b) {
        np_json_free(root);
        return false;
    }

    memset(out, 0, sizeof(*out));

    const np_json_val *ids = np_json_obj_get(root, "installedIds");
    if (ids && ids->type == NP_JSON_ARRAY) {
        for (size_t i = 0; i < ids->u.arr.count && out->installed_count < NP_MAX_INSTALLED_IDS; i++) {
            const char *s = np_json_as_str(ids->u.arr.items[i], NULL);
            if (s && s[0]) {
                copy_str(out->installed_ids[out->installed_count++], 96, s);
            }
        }
    }

    const np_json_val *inputs = np_json_obj_get(root, "inputs");
    if (inputs && inputs->type == NP_JSON_ARRAY) {
        for (size_t i = 0; i < inputs->u.arr.count && out->input_count < NP_MAX_INPUTS; i++) {
            const np_json_val *item = inputs->u.arr.items[i];
            if (!item || item->type != NP_JSON_OBJECT) continue;
            np_input_entry *e = &out->inputs[out->input_count++];
            copy_str(e->id, sizeof(e->id), np_json_as_str(np_json_obj_get(item, "id"), ""));
            e->port = (int)np_json_as_num(np_json_obj_get(item, "port"), (double)(i + 1));
            char def_appid[64];
            snprintf(def_appid, sizeof(def_appid), "com.webos.app.hdmi%d", e->port);
            copy_str(e->app_id, sizeof(e->app_id), np_json_as_str(np_json_obj_get(item, "appId"), def_appid));
            char def_label[32];
            snprintf(def_label, sizeof(def_label), "HDMI %d", e->port);
            copy_str(e->label, sizeof(e->label), np_json_as_str(np_json_obj_get(item, "label"), def_label));
            copy_str(e->friendly_name, sizeof(e->friendly_name),
                     np_json_as_str(np_json_obj_get(item, "friendlyName"), e->label));
            e->connected = np_json_as_bool(np_json_obj_get(item, "connected"), false);
            e->active = np_json_as_bool(np_json_obj_get(item, "active"), false);
        }
    }

    const np_json_val *apps = np_json_obj_get(root, "apps");
    if (apps && apps->type == NP_JSON_ARRAY) {
        np_color def_col = HEX_RGBA(30, 39, 64);
        for (size_t i = 0; i < apps->u.arr.count && out->app_count < NP_MAX_APPS; i++) {
            const np_json_val *item = apps->u.arr.items[i];
            if (!item || item->type != NP_JSON_OBJECT) continue;
            const char *id = np_json_as_str(np_json_obj_get(item, "id"), NULL);
            if (!id || !id[0]) continue;
            np_app_entry *a = &out->apps[out->app_count++];
            copy_str(a->id, sizeof(a->id), id);
            copy_str(a->title, sizeof(a->title), np_json_as_str(np_json_obj_get(item, "title"), id));
            copy_str(a->icon, sizeof(a->icon), np_json_as_str(np_json_obj_get(item, "icon"), ""));
            copy_str(a->icon_color, sizeof(a->icon_color),
                     np_json_as_str(np_json_obj_get(item, "iconColor"), "#1e2740"));
            a->parsed_color = np_parse_hex_color(a->icon_color, def_col);
        }
    }

    np_json_free(root);
    return true;
}

static bool has_installed_id(const np_tv_state *st, const char *id) {
    if (!st || !id) return false;
    for (int i = 0; i < st->installed_count; i++) {
        if (strcmp(st->installed_ids[i], id) == 0) return true;
    }
    return false;
}

static const char *resolve_installed_id(int app_idx, const np_tv_state *st) {
    if (!st) return NULL;

    static const char *match_livetv[]   = { "com.webos.app.livetv", NULL };
    static const char *match_prime[]    = { "amazon", "amazon.lovefilm.de", "com.amazon.ignition", NULL };
    static const char *match_netflix[]  = { "netflix", NULL };
    static const char *match_disney[]   = { "com.disney.disneyplus-prod", "com.disney.disneyplus", NULL };
    static const char *match_youtube[]  = { "youtube.leanback.v4", "youtube.leanback.kids.v4", NULL };
    static const char *match_mediaset[] = { "it.mediaset.infinity", "mediasetplay", "com.mediaset.infinity", NULL };
    static const char *match_raiplay[]  = { "it.rainet.raiplay", "raiplay", NULL };
    static const char *match_spotify[]  = { "spotify-beehive", "com.spotify.tv", "spotify", NULL };
    static const char **exact_lists[NP_APP_COUNT] = {
        match_livetv, match_prime, match_netflix, match_disney,
        match_youtube, match_mediaset, match_raiplay, match_spotify
    };

    for (const char **m = exact_lists[app_idx]; *m; m++) {
        if (has_installed_id(st, *m)) return *m;
    }

    if (app_idx == NP_APP_LIVETV) return NULL;

    /* Fuzzy match installed IDs */
    for (int i = 0; i < st->installed_count; i++) {
        const char *cid = st->installed_ids[i];
        if (app_idx == NP_APP_PRIME) {
            if (ci_contains(cid, "alexa")) continue;
            if (ci_starts_with(cid, "amazon") || ci_contains(cid, "primevideo") || ci_contains(cid, "prime")) {
                return cid;
            }
        } else if (app_idx == NP_APP_NETFLIX) {
            if (ci_starts_with(cid, "netflix")) return cid;
        } else if (app_idx == NP_APP_DISNEY) {
            if (ci_contains(cid, "disney")) return cid;
        } else if (app_idx == NP_APP_YOUTUBE) {
            if (ci_starts_with(cid, "youtube")) return cid;
        } else if (app_idx == NP_APP_MEDIASET) {
            if (ci_contains(cid, "mediaset") || ci_contains(cid, "infinity")) return cid;
        } else if (app_idx == NP_APP_RAIPLAY) {
            if (ci_contains(cid, "raiplay")) return cid;
        } else if (app_idx == NP_APP_SPOTIFY) {
            if (ci_contains(cid, "spotify")) return cid;
        }
    }

    /* Fuzzy match app titles */
    for (int i = 0; i < st->app_count; i++) {
        const np_app_entry *a = &st->apps[i];
        if (app_idx == NP_APP_PRIME) {
            if (ci_contains(a->id, "alexa") || ci_contains(a->title, "alexa")) continue;
            if (ci_starts_with(a->title, "amazon") || ci_contains(a->title, "prime video")) return a->id;
        } else if (app_idx == NP_APP_NETFLIX) {
            if (ci_starts_with(a->title, "netflix")) return a->id;
        } else if (app_idx == NP_APP_DISNEY) {
            if (ci_contains(a->title, "disney")) return a->id;
        } else if (app_idx == NP_APP_YOUTUBE) {
            if (ci_starts_with(a->title, "youtube")) return a->id;
        } else if (app_idx == NP_APP_MEDIASET) {
            if (ci_contains(a->title, "mediaset") || ci_contains(a->title, "infinity")) return a->id;
        } else if (app_idx == NP_APP_RAIPLAY) {
            if (ci_contains(a->title, "raiplay") || ci_contains(a->title, "rai play")) return a->id;
        } else if (app_idx == NP_APP_SPOTIFY) {
            if (ci_contains(a->title, "spotify")) return a->id;
        }
    }

    return NULL;
}

int np_build_blades(const np_tv_state *st, np_blade out[NP_MAX_BLADES]) {
    for (int i = 0; i < NP_APP_COUNT; i++) {
        const np_app_theme *t = &APP_THEMES[i];
        const char *found = resolve_installed_id(i, st);
        memset(&out[i], 0, sizeof(out[i]));
        copy_str(out[i].key, sizeof(out[i].key), t->key);
        copy_str(out[i].title, sizeof(out[i].title), t->title);
        copy_str(out[i].app_id, sizeof(out[i].app_id), found ? found : t->default_id);
        copy_str(out[i].store_query, sizeof(out[i].store_query), t->store_query);
        out[i].installed = (found != NULL);
        out[i].theme_index = i;
    }
    return NP_APP_COUNT;
}

void np_shorten_input_label(const np_input_entry *inp, char *out, size_t out_sz) {
    char fallback[32];
    snprintf(fallback, sizeof(fallback), "HDMI %d", inp ? inp->port : 1);
    const char *raw = fallback;
    if (inp && inp->friendly_name[0]) raw = inp->friendly_name;
    else if (inp && inp->label[0]) raw = inp->label;

    while (*raw && isspace((unsigned char)*raw)) raw++;

    if (ci_contains(raw, "playstation 5") || ci_contains(raw, "playstation5") || ci_contains(raw, "ps5")) {
        copy_str(out, out_sz, "PS5");
        return;
    }
    if (ci_contains(raw, "playstation 4") || ci_contains(raw, "playstation4") || ci_contains(raw, "ps4")) {
        copy_str(out, out_sz, "PS4");
        return;
    }
    if (ci_contains(raw, "apple tv") || ci_contains(raw, "appletv")) {
        copy_str(out, out_sz, "Apple TV");
        return;
    }
    if (ci_contains(raw, "nintendo switch") || ci_contains(raw, "switch")) {
        copy_str(out, out_sz, "Switch");
        return;
    }
    if (ci_contains(raw, "xbox")) {
        copy_str(out, out_sz, "Xbox");
        return;
    }

    size_t len = strlen(raw);
    while (len > 0 && isspace((unsigned char)raw[len - 1])) len--;
    if (len > 14) {
        size_t keep = 13;
        while (keep > 0 && isspace((unsigned char)raw[keep - 1])) keep--;
        if (keep + 4 < out_sz) {
            memcpy(out, raw, keep);
            /* UTF-8 ellipsis U+2026 */
            out[keep]     = '\xe2';
            out[keep + 1] = '\x80';
            out[keep + 2] = '\xa6';
            out[keep + 3] = '\0';
            return;
        }
    }
    if (len >= out_sz) len = out_sz - 1;
    memcpy(out, raw, len);
    out[len] = '\0';
}

bool np_is_console_label(const char *label) {
    if (!label) return false;
    while (*label && isspace((unsigned char)*label)) label++;
    return ci_starts_with(label, "ps5") ||
           ci_starts_with(label, "ps4") ||
           ci_starts_with(label, "playstation") ||
           ci_starts_with(label, "xbox") ||
           ci_starts_with(label, "switch");
}

void np_initials_for(const char *title, char out[4]) {
    if (!title || !title[0]) {
        out[0] = '?';
        out[1] = '\0';
        return;
    }
    while (*title && isspace((unsigned char)*title)) title++;
    if (!*title) {
        out[0] = '?';
        out[1] = '\0';
        return;
    }
    char first = (char)toupper((unsigned char)title[0]);
    const char *p = title;
    while (*p && !isspace((unsigned char)*p)) p++;
    while (*p && isspace((unsigned char)*p)) p++;
    if (*p) {
        out[0] = first;
        out[1] = (char)toupper((unsigned char)*p);
        out[2] = '\0';
    } else {
        out[0] = first;
        out[1] = title[1] ? (char)toupper((unsigned char)title[1]) : '\0';
        out[2] = '\0';
    }
}

static int cmp_inputs(const void *pa, const void *pb) {
    const np_input_entry *a = (const np_input_entry *)pa;
    const np_input_entry *b = (const np_input_entry *)pb;
    if (a->connected != b->connected) return a->connected ? -1 : 1;
    return a->port - b->port;
}

int np_build_bottom_strip(const np_tv_state *st, np_strip_item out[NP_MAX_STRIP_ITEMS]) {
    np_input_entry sorted[NP_MAX_INPUTS];
    int count = 0;

    if (st && st->input_count > 0) {
        count = st->input_count;
        if (count > NP_MAX_INPUTS) count = NP_MAX_INPUTS;
        memcpy(sorted, st->inputs, (size_t)count * sizeof(np_input_entry));
    } else {
        count = 3;
        for (int i = 0; i < 3; i++) {
            memset(&sorted[i], 0, sizeof(sorted[i]));
            sorted[i].port = i + 1;
            snprintf(sorted[i].id, sizeof(sorted[i].id), "HDMI_%d", i + 1);
            snprintf(sorted[i].app_id, sizeof(sorted[i].app_id), "com.webos.app.hdmi%d", i + 1);
            snprintf(sorted[i].label, sizeof(sorted[i].label), "HDMI %d", i + 1);
            snprintf(sorted[i].friendly_name, sizeof(sorted[i].friendly_name), "HDMI %d", i + 1);
            sorted[i].connected = false;
        }
    }

    qsort(sorted, (size_t)count, sizeof(np_input_entry), cmp_inputs);

    int out_count = 0;
    int hdmi_limit = count < 3 ? count : 3;
    for (int i = 0; i < hdmi_limit; i++) {
        np_strip_item *it = &out[out_count++];
        memset(it, 0, sizeof(*it));
        it->kind = NP_STRIP_INPUT;
        snprintf(it->key, sizeof(it->key), "hdmi_%d", sorted[i].port);
        if (sorted[i].app_id[0]) {
            copy_str(it->app_id, sizeof(it->app_id), sorted[i].app_id);
        } else {
            snprintf(it->app_id, sizeof(it->app_id), "com.webos.app.hdmi%d", sorted[i].port);
        }
        np_shorten_input_label(&sorted[i], it->label, sizeof(it->label));
        char port_hint[24];
        snprintf(port_hint, sizeof(port_hint), "HDMI %d", sorted[i].port);
        if (ci_strcmp(it->label, port_hint) != 0) {
            copy_str(it->sublabel, sizeof(it->sublabel), port_hint);
        }
        it->connected = sorted[i].connected;
        it->is_console = np_is_console_label(it->label);
    }

    /* Tutte le app */
    {
        np_strip_item *it = &out[out_count++];
        memset(it, 0, sizeof(*it));
        it->kind = NP_STRIP_ALL_APPS;
        copy_str(it->key, sizeof(it->key), "all_apps");
        copy_str(it->label, sizeof(it->label), "Tutte le app");
    }

    /* Impostazioni */
    {
        np_strip_item *it = &out[out_count++];
        memset(it, 0, sizeof(*it));
        it->kind = NP_STRIP_SETTINGS;
        copy_str(it->key, sizeof(it->key), "settings");
        copy_str(it->app_id, sizeof(it->app_id), "com.palm.app.settings");
        copy_str(it->label, sizeof(it->label), "Impostazioni");
    }

    return out_count;
}

static bool is_hdmi_app_id(const char *id) {
    if (!ci_starts_with(id, "com.webos.app.hdmi")) return false;
    const char *p = id + 18;
    if (!*p) return false;
    while (*p) {
        if (!isdigit((unsigned char)*p)) return false;
        p++;
    }
    return true;
}

static int cmp_apps(const void *pa, const void *pb) {
    const np_app_entry *a = (const np_app_entry *)pa;
    const np_app_entry *b = (const np_app_entry *)pb;
    const char *ta = a->title[0] ? a->title : a->id;
    const char *tb = b->title[0] ? b->title : b->id;
    return ci_strcmp(ta, tb);
}

int np_build_all_apps(const np_tv_state *st, np_app_entry *out, int max_out) {
    if (!st || !out || max_out <= 0) return 0;
    int n = 0;
    for (int i = 0; i < st->app_count && n < max_out; i++) {
        const np_app_entry *a = &st->apps[i];
        if (!a->id[0]) continue;
        if (strcmp(a->id, "com.webosinc.launcher") == 0) continue;
        if (is_hdmi_app_id(a->id)) continue;
        out[n++] = *a;
    }
    qsort(out, (size_t)n, sizeof(np_app_entry), cmp_apps);
    return n;
}

static int clamp_i(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

np_focus np_move_focus(np_focus cur, np_dir dir, np_nav_dims dims) {
    int blade_count = dims.blade_count > 0 ? dims.blade_count : 5;
    int strip_count = dims.strip_count > 0 ? dims.strip_count : 5;
    int drawer_count = dims.drawer_count;
    int drawer_cols = dims.drawer_cols > 0 ? dims.drawer_cols : NP_DRAWER_COLS;

    if (cur.zone == NP_ZONE_DRAWER) {
        if (drawer_count <= 0) return cur;
        int i = cur.index;
        if (dir == NP_DIR_LEFT) {
            i = (i > 0) ? (i - 1) : 0;
        } else if (dir == NP_DIR_RIGHT) {
            i = (i < drawer_count - 1) ? (i + 1) : (drawer_count - 1);
        } else if (dir == NP_DIR_UP) {
            if (i - drawer_cols >= 0) i -= drawer_cols;
        } else if (dir == NP_DIR_DOWN) {
            int cur_row = i / drawer_cols;
            int last_row = (drawer_count - 1) / drawer_cols;
            if (cur_row < last_row) {
                i = clamp_i(i + drawer_cols, 0, drawer_count - 1);
            }
        }
        np_focus next = { NP_ZONE_DRAWER, i };
        return next;
    }

    if (cur.zone == NP_ZONE_BLADES) {
        if (dir == NP_DIR_LEFT) {
            np_focus next = { NP_ZONE_BLADES, clamp_i(cur.index - 1, 0, blade_count - 1) };
            return next;
        }
        if (dir == NP_DIR_RIGHT) {
            np_focus next = { NP_ZONE_BLADES, clamp_i(cur.index + 1, 0, blade_count - 1) };
            return next;
        }
        if (dir == NP_DIR_DOWN) {
            float denom = (blade_count > 1) ? (float)(blade_count - 1) : 1.0f;
            int mapped = (int)lroundf(((float)cur.index / denom) * (float)(strip_count - 1));
            np_focus next = { NP_ZONE_STRIP, clamp_i(mapped, 0, strip_count - 1) };
            return next;
        }
        return cur;
    }

    if (cur.zone == NP_ZONE_STRIP) {
        if (dir == NP_DIR_LEFT) {
            np_focus next = { NP_ZONE_STRIP, clamp_i(cur.index - 1, 0, strip_count - 1) };
            return next;
        }
        if (dir == NP_DIR_RIGHT) {
            np_focus next = { NP_ZONE_STRIP, clamp_i(cur.index + 1, 0, strip_count - 1) };
            return next;
        }
        if (dir == NP_DIR_UP) {
            float denom = (strip_count > 1) ? (float)(strip_count - 1) : 1.0f;
            int mapped = (int)lroundf(((float)cur.index / denom) * (float)(blade_count - 1));
            np_focus next = { NP_ZONE_BLADES, clamp_i(mapped, 0, blade_count - 1) };
            return next;
        }
        return cur;
    }

    return cur;
}

void np_format_italian_clock(const struct tm *tm_local, char *time_out, size_t time_sz,
                             char *date_out, size_t date_sz) {
    if (!tm_local) return;
    if (time_out && time_sz > 0) {
        snprintf(time_out, time_sz, "%02d:%02d", tm_local->tm_hour, tm_local->tm_min);
    }
    if (date_out && date_sz > 0) {
        int wday = clamp_i(tm_local->tm_wday, 0, 6);
        int mon = clamp_i(tm_local->tm_mon, 0, 11);
        snprintf(date_out, date_sz, "%s, %d %s", DAYS_IT[wday], tm_local->tm_mday, MONTHS_IT[mon]);
    }
}

static const char *path_basename_safe(const char *p) {
    if (!p || !p[0]) return NULL;
    const char *slash = strrchr(p, '/');
    const char *base = slash ? (slash + 1) : p;
    if (!base[0] || strcmp(base, ".") == 0 || strcmp(base, "..") == 0) return NULL;
    return base;
}

bool np_parse_catalog_json_in(const char *json, size_t len, const char *fallback_cache_dir,
                              bool verify_files, np_catalog *out) {
    if (!json || !out) return false;
    np_json_val *root = np_json_parse(json, len);
    if (!root || root->type != NP_JSON_OBJECT) {
        np_json_free(root);
        return false;
    }

    const np_json_val *providers = np_json_obj_get(root, "providers");
    if (!providers || providers->type != NP_JSON_OBJECT) {
        np_json_free(root);
        return false;
    }

    memset(out, 0, sizeof(*out));
    out->updated_at = np_json_as_num(np_json_obj_get(root, "updatedAt"), 0.0);

    int total = 0;
    for (int app_i = 0; app_i < NP_APP_COUNT; app_i++) {
        const np_json_val *arr = np_json_obj_get(providers, APP_THEMES[app_i].key);
        if (!arr || arr->type != NP_JSON_ARRAY) continue;

        for (size_t j = 0; j < arr->u.arr.count && out->count[app_i] < NP_MAX_SHOWS_PER_APP; j++) {
            const np_json_val *it = arr->u.arr.items[j];
            if (!it || it->type != NP_JSON_OBJECT) continue;

            const char *local_path = np_json_as_str(np_json_obj_get(it, "localPath"), "");
            const char *img_url = np_json_as_str(np_json_obj_get(it, "imageUrl"), "");
            if (!local_path[0] && strncmp(img_url, "file://", 7) == 0) {
                local_path = img_url + 7;
            }

            char resolved[256] = {0};
            if (local_path[0] && (!verify_files || file_exists_nonempty(local_path))) {
                copy_str(resolved, sizeof(resolved), local_path);
            } else if (fallback_cache_dir && fallback_cache_dir[0]) {
                /* Inside webOS native jail, /var/lib/webosbrew is not mounted;
                   resolve against $APPDIR/assets/cache/<basename> instead. */
                const char *base = path_basename_safe(img_url[0] ? img_url : local_path);
                if (!base && local_path[0]) base = path_basename_safe(local_path);
                if (base) {
                    char cand[256];
                    snprintf(cand, sizeof(cand), "%s/%s", fallback_cache_dir, base);
                    if (!verify_files || file_exists_nonempty(cand)) {
                        copy_str(resolved, sizeof(resolved), cand);
                    }
                }
            }

            if (!resolved[0]) {
                continue;
            }

            np_show *s = &out->shows[app_i][out->count[app_i]++];
            s->id = (int)np_json_as_num(np_json_obj_get(it, "id"), 0.0);
            copy_str(s->title, sizeof(s->title), np_json_as_str(np_json_obj_get(it, "title"), ""));
            copy_str(s->year, sizeof(s->year), np_json_as_str(np_json_obj_get(it, "year"), ""));
            copy_str(s->provider_label, sizeof(s->provider_label),
                     np_json_as_str(np_json_obj_get(it, "providerLabel"), APP_THEMES[app_i].title));
            copy_str(s->local_path, sizeof(s->local_path), resolved);
            copy_str(s->remote_url, sizeof(s->remote_url),
                     np_json_as_str(np_json_obj_get(it, "remoteUrl"), ""));
            total++;
        }
    }

    np_json_free(root);
    return total > 0;
}

bool np_parse_catalog_json(const char *json, size_t len, bool verify_files, np_catalog *out) {
    return np_parse_catalog_json_in(json, len, NULL, verify_files, out);
}

bool np_load_catalog_file_in(const char *path, const char *fallback_cache_dir,
                             bool verify_files, np_catalog *out) {
    if (!path || !out) return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return false; }
    long sz = ftell(f);
    if (sz <= 0 || sz > 1024 * 1024) { fclose(f); return false; }
    rewind(f);

    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return false; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';

    bool ok = np_parse_catalog_json_in(buf, n, fallback_cache_dir, verify_files, out);
    free(buf);
    return ok;
}

bool np_load_catalog_file(const char *path, bool verify_files, np_catalog *out) {
    return np_load_catalog_file_in(path, NULL, verify_files, out);
}

const np_show *np_pick_backdrop(const np_catalog *cat, int app_idx, int cycle_idx) {
    if (!cat || app_idx < 0 || app_idx >= NP_APP_COUNT) return NULL;
    int n = cat->count[app_idx];
    if (n <= 0) return NULL;
    int idx = cycle_idx % n;
    if (idx < 0) idx += n;
    return &cat->shows[app_idx][idx];
}

void np_compute_layout(int width, int height, int blade_count, np_layout *out) {
    float vw = (float)width * 0.01f;
    float vh = (float)height * 0.01f;

    memset(out, 0, sizeof(*out));
    out->screen = (np_rect){ 0.0f, 0.0f, (float)width, (float)height };
    /* .backdrop-stage: bottom: 18vh */
    out->backdrop_stage = (np_rect){ 0.0f, 0.0f, (float)width, (float)height - 18.0f * vh };
    /* .fx-glow: top: 0, right: 0, width: 50vw, height: 44vh */
    out->fx_glow = (np_rect){ 50.0f * vw, 0.0f, 50.0f * vw, 44.0f * vh };

    /* .room-label: left: 3.4vw, top: 3.6vh */
    out->room_x = 3.4f * vw;
    out->room_y = 3.6f * vh;

    /* .show-credit: left: 50%, top: 10.6vh, width: 74vw */
    out->show_center_x = (float)width * 0.5f;
    out->show_top_y = 10.6f * vh;
    out->show_max_w = 74.0f * vw;

    /* .app-cards: single centered row of 8 compact cards (9.4vw x 5.5vw, 1.1vw gap) */
    int n = clamp_i(blade_count, 1, NP_MAX_BLADES);
    float card_w = (n > 5) ? (9.4f * vw) : (10.8f * vw);
    float card_h = (n > 5) ? (5.5f * vw) : (6.2f * vw);
    float gap = (n > 5) ? (1.1f * vw) : (1.6f * vw);
    float total_w = (float)n * card_w + (float)(n - 1) * gap;
    float start_x = ((float)width - total_w) * 0.5f;
    float card_y = (float)height - 15.6f * vh - card_h;

    for (int i = 0; i < n; i++) {
        out->blade_rects[i] = (np_rect){
            start_x + (float)i * (card_w + gap),
            card_y,
            card_w,
            card_h
        };
    }

    out->blade_radius = (n > 5) ? (0.85f * vw) : (0.9f * vw);
    out->cursor_pad = (n > 5) ? (0.38f * vw) : (0.46f * vw);
    out->cursor_radius = (n > 5) ? (0.98f * vw) : (1.05f * vw);

    /* .lower-bar: left: 3.1vw, right: 3.1vw, bottom: 3.8vh */
    out->lower_left_x = 3.1f * vw;
    out->lower_right_x = (float)width - 3.1f * vw;
    /* Approximate dock height ~3.2vw, bottom 3.8vh */
    float dock_h = 3.2f * vw;
    out->lower_center_y = (float)height - 3.8f * vh - dock_h * 0.5f;

    /* .drawer-backdrop: padding 5.5vh 4.5vw 5vh */
    float dx = 4.5f * vw;
    float dy = 14.5f * vh;
    float dw = (float)width - 9.0f * vw;
    float dh = (float)height - dy - 5.0f * vh;
    out->drawer_grid = (np_rect){ dx, dy, dw, dh };
    out->drawer_gap = 1.3f * vw;
    out->drawer_tile_w = (dw - (float)(NP_DRAWER_COLS - 1) * out->drawer_gap) / (float)NP_DRAWER_COLS;
    out->drawer_tile_h = 15.5f * vh;
    out->drawer_tile_radius = 1.0f * vw;
}

float np_ease_out_cubic(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    float u = 1.0f - t;
    return 1.0f - u * u * u;
}
