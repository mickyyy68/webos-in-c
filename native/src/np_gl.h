#ifndef NP_GL_H
#define NP_GL_H

#include "np_state.h"

#include <stdbool.h>
#include <stdint.h>

typedef unsigned int np_tex_id;

typedef struct np_gl np_gl;

np_gl *np_gl_create(int width, int height);
void np_gl_destroy(np_gl *gl);
void np_gl_resize(np_gl *gl, int width, int height);

void np_gl_begin_frame(np_gl *gl, np_color clear_color);

/* Texture management */
np_tex_id np_gl_upload_rgba(const uint8_t *rgba, int width, int height);
void np_gl_delete_tex(np_tex_id tex);

/* Draw primitives (all coordinates in top-left origin pixels) */
void np_gl_draw_rounded_rect(np_gl *gl, np_rect r, float radius,
                             np_color top_col, np_color bot_col,
                             float border_w, np_color border_col);

void np_gl_draw_tex(np_gl *gl, np_tex_id tex, np_rect dst, np_color tint);

void np_gl_draw_tex_cover(np_gl *gl, np_tex_id tex, int tex_w, int tex_h,
                          np_rect dst, float align_x, float align_y, float alpha);

void np_gl_draw_radial(np_gl *gl, np_rect dst, float cx_uv, float cy_uv,
                       float rx_uv, float ry_uv, np_color center_col);

void np_gl_draw_cinema_veil(np_gl *gl, np_rect screen);

void np_gl_push_scissor(np_gl *gl, np_rect r);
void np_gl_pop_scissor(np_gl *gl);

#endif
