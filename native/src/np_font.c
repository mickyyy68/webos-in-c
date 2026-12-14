#include "np_font.h"

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef NP_PLATFORM_WEBOS
#include <SDL.h>
#include <SDL_ttf.h>
#else
#include <ft2build.h>
#include FT_FREETYPE_H
#endif

#define NP_TEXT_CACHE_CAP 96
#define NP_FACE_CACHE_CAP 16

typedef struct {
    np_font_weight weight;
    int px_size;
    float tracking_em;
    bool uppercase;
    char text[160];
    np_tex_id tex;
    int w;
    int h;
    uint64_t last_used;
} text_cache_entry;

#ifdef NP_PLATFORM_WEBOS
typedef struct {
    np_font_weight weight;
    int px_size;
    TTF_Font *font;
} ttf_face_entry;
#endif

struct np_fonts {
    char paths[NP_FONT_WEIGHT_COUNT][512];
    text_cache_entry cache[NP_TEXT_CACHE_CAP];
    uint64_t clock;
#ifdef NP_PLATFORM_WEBOS
    ttf_face_entry faces[NP_FACE_CACHE_CAP];
    int face_count;
#else
    FT_Library ft_lib;
    FT_Face ft_faces[NP_FONT_WEIGHT_COUNT];
#endif
};

static uint32_t utf8_next(const char **p) {
    const unsigned char *s = (const unsigned char *)(*p);
    if (!*s) return 0;
    uint32_t cp = 0;
    if (s[0] < 0x80) {
        cp = s[0];
        *p += 1;
    } else if ((s[0] & 0xE0) == 0xC0 && s[1]) {
        cp = ((uint32_t)(s[0] & 0x1F) << 6) | (uint32_t)(s[1] & 0x3F);
        *p += 2;
    } else if ((s[0] & 0xF0) == 0xE0 && s[1] && s[2]) {
        cp = ((uint32_t)(s[0] & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (uint32_t)(s[2] & 0x3F);
        *p += 3;
    } else if ((s[0] & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) {
        cp = ((uint32_t)(s[0] & 0x07) << 18) | ((uint32_t)(s[1] & 0x3F) << 12) |
             ((uint32_t)(s[2] & 0x3F) << 6) | (uint32_t)(s[3] & 0x3F);
        *p += 4;
    } else {
        cp = '?';
        *p += 1;
    }
    return cp;
}

static uint32_t upper_cp(uint32_t cp) {
    if (cp >= 'a' && cp <= 'z') return cp - 32;
    /* Latin-1 accented lowercase (à..ö, ø..þ) */
    if ((cp >= 0xE0 && cp <= 0xF6) || (cp >= 0xF8 && cp <= 0xFE)) return cp - 32;
    return cp;
}

static bool file_readable(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

np_fonts *np_fonts_create(const char *asset_dir) {
    np_fonts *f = (np_fonts *)calloc(1, sizeof(np_fonts));
    if (!f) return NULL;

    static const char *names[NP_FONT_WEIGHT_COUNT] = {
        "fonts/jost-300.ttf",
        "fonts/jost-400.ttf",
        "fonts/jost-500.ttf"
    };

    for (int i = 0; i < NP_FONT_WEIGHT_COUNT; i++) {
        snprintf(f->paths[i], sizeof(f->paths[i]), "%s/%s", asset_dir, names[i]);
        if (!file_readable(f->paths[i])) {
            snprintf(f->paths[i], sizeof(f->paths[i]), "/usr/share/fonts/DroidSans.ttf");
        }
    }

#ifdef NP_PLATFORM_WEBOS
    if (TTF_Init() != 0) {
        fprintf(stderr, "[np_font] TTF_Init failed\n");
    }
#else
    if (FT_Init_FreeType(&f->ft_lib) != 0) {
        fprintf(stderr, "[np_font] FT_Init_FreeType failed\n");
        free(f);
        return NULL;
    }
    for (int i = 0; i < NP_FONT_WEIGHT_COUNT; i++) {
        if (FT_New_Face(f->ft_lib, f->paths[i], 0, &f->ft_faces[i]) != 0) {
            fprintf(stderr, "[np_font] failed to load font %s\n", f->paths[i]);
            f->ft_faces[i] = NULL;
        }
    }
#endif
    return f;
}

void np_fonts_destroy(np_fonts *f) {
    if (!f) return;
    for (int i = 0; i < NP_TEXT_CACHE_CAP; i++) {
        if (f->cache[i].tex) np_gl_delete_tex(f->cache[i].tex);
    }
#ifdef NP_PLATFORM_WEBOS
    for (int i = 0; i < f->face_count; i++) {
        if (f->faces[i].font) TTF_CloseFont(f->faces[i].font);
    }
    TTF_Quit();
#else
    for (int i = 0; i < NP_FONT_WEIGHT_COUNT; i++) {
        if (f->ft_faces[i]) FT_Done_Face(f->ft_faces[i]);
    }
    if (f->ft_lib) FT_Done_FreeType(f->ft_lib);
#endif
    free(f);
}

#ifdef NP_PLATFORM_WEBOS

static TTF_Font *get_ttf_font(np_fonts *f, np_font_weight weight, int px_size) {
    if (px_size < 8) px_size = 8;
    for (int i = 0; i < f->face_count; i++) {
        if (f->faces[i].weight == weight && f->faces[i].px_size == px_size) {
            return f->faces[i].font;
        }
    }
    TTF_Font *font = TTF_OpenFont(f->paths[weight], px_size);
    if (!font) font = TTF_OpenFont(f->paths[NP_FONT_REGULAR], px_size);
    if (!font) return NULL;
    if (f->face_count < NP_FACE_CACHE_CAP) {
        f->faces[f->face_count].weight = weight;
        f->faces[f->face_count].px_size = px_size;
        f->faces[f->face_count].font = font;
        f->face_count++;
    }
    return font;
}

static bool rasterize_line(np_fonts *f, np_font_weight weight, int px_size,
                           float tracking_em, bool uppercase, const char *utf8,
                           uint8_t **out_rgba, int *out_w, int *out_h) {
    TTF_Font *font = get_ttf_font(f, weight, px_size);
    if (!font || !utf8 || !utf8[0]) return false;

    int track_px = (int)lroundf(tracking_em * (float)px_size);
    int line_h = TTF_FontHeight(font);
    if (line_h < px_size) line_h = px_size;

    uint32_t cps[160];
    int count = 0;
    const char *p = utf8;
    while (*p && count < 159) {
        uint32_t cp = utf8_next(&p);
        if (uppercase) cp = upper_cp(cp);
        cps[count++] = cp;
    }
    if (count == 0) return false;

    int total_w = 0;
    int advances[160];
    for (int i = 0; i < count; i++) {
        int adv = px_size / 2;
        if (cps[i] <= 0xFFFF) {
            TTF_GlyphMetrics(font, (Uint16)cps[i], NULL, NULL, NULL, NULL, &adv);
        }
        advances[i] = adv;
        total_w += adv + ((i + 1 < count) ? track_px : 0);
    }
    total_w += 4;
    if (total_w <= 0) total_w = 4;

    uint8_t *buf = (uint8_t *)calloc((size_t)total_w * (size_t)line_h * 4, 1);
    if (!buf) return false;

    SDL_Color white = { 255, 255, 255, 255 };
    int pen_x = 1;
    for (int i = 0; i < count; i++) {
        if (cps[i] != ' ' && cps[i] <= 0xFFFF) {
            SDL_Surface *g = TTF_RenderGlyph_Blended(font, (Uint16)cps[i], white);
            if (g) {
                SDL_Surface *rgba = SDL_ConvertSurfaceFormat(g, SDL_PIXELFORMAT_ABGR8888, 0);
                SDL_FreeSurface(g);
                if (rgba) {
                    for (int y = 0; y < rgba->h && y < line_h; y++) {
                        const uint8_t *src = (const uint8_t *)rgba->pixels + (size_t)y * (size_t)rgba->pitch;
                        for (int x = 0; x < rgba->w; x++) {
                            int dx = pen_x + x;
                            if (dx < 0 || dx >= total_w) continue;
                            uint8_t a = src[x * 4 + 3];
                            if (a == 0) continue;
                            uint8_t *dst = buf + ((size_t)y * (size_t)total_w + (size_t)dx) * 4;
                            dst[0] = 255;
                            dst[1] = 255;
                            dst[2] = 255;
                            if (a > dst[3]) dst[3] = a;
                        }
                    }
                    SDL_FreeSurface(rgba);
                }
            }
        }
        pen_x += advances[i] + track_px;
    }

    *out_rgba = buf;
    *out_w = total_w;
    *out_h = line_h;
    return true;
}

#else /* macOS / desktop: FreeType2 directly */

static bool rasterize_line(np_fonts *f, np_font_weight weight, int px_size,
                           float tracking_em, bool uppercase, const char *utf8,
                           uint8_t **out_rgba, int *out_w, int *out_h) {
    FT_Face face = f->ft_faces[weight];
    if (!face) face = f->ft_faces[NP_FONT_REGULAR];
    if (!face || !utf8 || !utf8[0]) return false;

    if (px_size < 8) px_size = 8;
    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)px_size);

    int track_px = (int)lroundf(tracking_em * (float)px_size);
    int ascent = (int)(face->size->metrics.ascender >> 6);
    int descent = (int)(-face->size->metrics.descender >> 6);
    int line_h = ascent + descent;
    if (line_h < px_size) line_h = px_size;

    uint32_t cps[160];
    int count = 0;
    const char *p = utf8;
    while (*p && count < 159) {
        uint32_t cp = utf8_next(&p);
        if (uppercase) cp = upper_cp(cp);
        cps[count++] = cp;
    }
    if (count == 0) return false;

    int total_w = 2;
    for (int i = 0; i < count; i++) {
        if (FT_Load_Char(face, cps[i], FT_LOAD_DEFAULT) == 0) {
            total_w += (int)(face->glyph->advance.x >> 6);
        } else {
            total_w += px_size / 2;
        }
        if (i + 1 < count) total_w += track_px;
    }
    total_w += 4;
    if (total_w <= 0) total_w = 4;

    uint8_t *buf = (uint8_t *)calloc((size_t)total_w * (size_t)line_h * 4, 1);
    if (!buf) return false;

    int pen_x = 1;
    for (int i = 0; i < count; i++) {
        if (FT_Load_Char(face, cps[i], FT_LOAD_RENDER) == 0) {
            FT_GlyphSlot g = face->glyph;
            FT_Bitmap *bm = &g->bitmap;
            int gx = pen_x + g->bitmap_left;
            int gy = ascent - g->bitmap_top;

            for (unsigned int y = 0; y < bm->rows; y++) {
                int dy = gy + (int)y;
                if (dy < 0 || dy >= line_h) continue;
                const uint8_t *src = bm->buffer + (size_t)y * (size_t)bm->pitch;
                for (unsigned int x = 0; x < bm->width; x++) {
                    int dx = gx + (int)x;
                    if (dx < 0 || dx >= total_w) continue;
                    uint8_t a = src[x];
                    if (a == 0) continue;
                    uint8_t *dst = buf + ((size_t)dy * (size_t)total_w + (size_t)dx) * 4;
                    dst[0] = 255;
                    dst[1] = 255;
                    dst[2] = 255;
                    if (a > dst[3]) dst[3] = a;
                }
            }
            pen_x += (int)(g->advance.x >> 6) + track_px;
        } else {
            pen_x += px_size / 2 + track_px;
        }
    }

    *out_rgba = buf;
    *out_w = total_w;
    *out_h = line_h;
    return true;
}

#endif

static text_cache_entry *get_or_render(np_fonts *f, np_font_weight weight, int px_size,
                                       float tracking_em, bool uppercase, const char *utf8) {
    if (!f || !utf8 || !utf8[0]) return NULL;
    f->clock++;

    int oldest_idx = 0;
    uint64_t oldest_clk = UINT64_MAX;
    for (int i = 0; i < NP_TEXT_CACHE_CAP; i++) {
        text_cache_entry *e = &f->cache[i];
        if (e->tex && e->weight == weight && e->px_size == px_size &&
            fabsf(e->tracking_em - tracking_em) < 0.001f &&
            e->uppercase == uppercase && strcmp(e->text, utf8) == 0) {
            e->last_used = f->clock;
            return e;
        }
        if (!e->tex) {
            oldest_idx = i;
            oldest_clk = 0;
        } else if (e->last_used < oldest_clk) {
            oldest_clk = e->last_used;
            oldest_idx = i;
        }
    }

    uint8_t *rgba = NULL;
    int w = 0, h = 0;
    if (!rasterize_line(f, weight, px_size, tracking_em, uppercase, utf8, &rgba, &w, &h)) {
        return NULL;
    }

    text_cache_entry *slot = &f->cache[oldest_idx];
    if (slot->tex) np_gl_delete_tex(slot->tex);

    slot->tex = np_gl_upload_rgba(rgba, w, h);
    free(rgba);
    slot->weight = weight;
    slot->px_size = px_size;
    slot->tracking_em = tracking_em;
    slot->uppercase = uppercase;
    strncpy(slot->text, utf8, sizeof(slot->text) - 1);
    slot->text[sizeof(slot->text) - 1] = '\0';
    slot->w = w;
    slot->h = h;
    slot->last_used = f->clock;
    return slot;
}

void np_fonts_measure(np_fonts *fonts, np_font_weight weight, int px_size,
                      float tracking_em, bool uppercase, const char *utf8,
                      float *out_w, float *out_h) {
    if (out_w) *out_w = 0.0f;
    if (out_h) *out_h = (float)px_size;
    text_cache_entry *e = get_or_render(fonts, weight, px_size, tracking_em, uppercase, utf8);
    if (!e) return;
    if (out_w) *out_w = (float)e->w;
    if (out_h) *out_h = (float)e->h;
}

void np_fonts_draw(np_fonts *fonts, np_gl *gl, np_font_weight weight, int px_size,
                   float tracking_em, bool uppercase, const char *utf8,
                   float x, float y, float align_x, np_color color) {
    text_cache_entry *e = get_or_render(fonts, weight, px_size, tracking_em, uppercase, utf8);
    if (!e || !e->tex) return;
    np_rect dst = { x - (float)e->w * align_x, y, (float)e->w, (float)e->h };
    np_gl_draw_tex(gl, e->tex, dst, color);
}

void np_fonts_draw_wrapped(np_fonts *fonts, np_gl *gl, np_font_weight weight, int px_size,
                           float tracking_em, bool uppercase, const char *utf8,
                           float x, float y, float max_w, float line_height,
                           int max_lines, float align_x, np_color color) {
    if (!utf8 || !utf8[0] || max_lines <= 0) return;

    float full_w = 0.0f, full_h = 0.0f;
    np_fonts_measure(fonts, weight, px_size, tracking_em, uppercase, utf8, &full_w, &full_h);
    if (full_w <= max_w || max_lines == 1) {
        np_fonts_draw(fonts, gl, weight, px_size, tracking_em, uppercase, utf8, x, y, align_x, color);
        return;
    }

    /* Word-wrap up to max_lines */
    char copy[256];
    strncpy(copy, utf8, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';

    char *words[64];
    int word_count = 0;
    char *tok = strtok(copy, " ");
    while (tok && word_count < 64) {
        words[word_count++] = tok;
        tok = strtok(NULL, " ");
    }

    int wi = 0;
    for (int line = 0; line < max_lines && wi < word_count; line++) {
        char buf[160] = {0};
        while (wi < word_count) {
            char cand[160];
            if (buf[0]) snprintf(cand, sizeof(cand), "%s %s", buf, words[wi]);
            else snprintf(cand, sizeof(cand), "%s", words[wi]);

            float cw = 0.0f;
            np_fonts_measure(fonts, weight, px_size, tracking_em, uppercase, cand, &cw, NULL);
            if (cw > max_w && buf[0] && line < max_lines - 1) {
                break;
            }
            strncpy(buf, cand, sizeof(buf) - 1);
            wi++;
        }
        np_fonts_draw(fonts, gl, weight, px_size, tracking_em, uppercase, buf,
                      x, y + (float)line * (float)px_size * line_height, align_x, color);
    }
}
