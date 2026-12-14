#ifndef NP_FONT_H
#define NP_FONT_H

#include "np_gl.h"
#include "np_state.h"

#include <stdbool.h>

typedef enum {
    NP_FONT_LIGHT = 0,   /* Jost 300 */
    NP_FONT_REGULAR = 1, /* Jost 400 */
    NP_FONT_MEDIUM = 2,  /* Jost 500 */
    NP_FONT_WEIGHT_COUNT
} np_font_weight;

typedef struct np_fonts np_fonts;

np_fonts *np_fonts_create(const char *asset_dir);
void np_fonts_destroy(np_fonts *fonts);

/* Measure a single-line string (in pixels) */
void np_fonts_measure(np_fonts *fonts, np_font_weight weight, int px_size,
                      float tracking_em, bool uppercase, const char *utf8,
                      float *out_w, float *out_h);

/* Draw a single-line string; align_x: 0.0=left, 0.5=center, 1.0=right */
void np_fonts_draw(np_fonts *fonts, np_gl *gl, np_font_weight weight, int px_size,
                   float tracking_em, bool uppercase, const char *utf8,
                   float x, float y, float align_x, np_color color);

/* Draw up to max_lines wrapped text (for show titles & drawer app titles) */
void np_fonts_draw_wrapped(np_fonts *fonts, np_gl *gl, np_font_weight weight, int px_size,
                           float tracking_em, bool uppercase, const char *utf8,
                           float x, float y, float max_w, float line_height,
                           int max_lines, float align_x, np_color color);

#endif
