#include "np_gl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef NP_PLATFORM_WEBOS
#include <GLES2/gl2.h>
#elif defined(__APPLE__)
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#else
#include <GLES2/gl2.h>
#endif

struct np_gl {
    int width;
    int height;
    GLuint vbo;

    GLuint prog_rect;
    GLint rect_a_pos;
    GLint rect_u_res;
    GLint rect_u_rect;
    GLint rect_u_radius;
    GLint rect_u_top;
    GLint rect_u_bot;
    GLint rect_u_border_w;
    GLint rect_u_border_col;

    GLuint prog_tex;
    GLint tex_a_pos;
    GLint tex_u_res;
    GLint tex_u_rect;
    GLint tex_u_uv;
    GLint tex_u_tint;
    GLint tex_u_sampler;

    GLuint prog_radial;
    GLint rad_a_pos;
    GLint rad_u_res;
    GLint rad_u_rect;
    GLint rad_u_center;
    GLint rad_u_radii;
    GLint rad_u_col;

    GLuint prog_veil;
    GLint veil_a_pos;
    GLint veil_u_res;
    GLint veil_u_rect;
};

static const char *VS_QUAD =
    "#ifdef GL_ES\n"
    "precision mediump float;\n"
    "#endif\n"
    "attribute vec2 a_pos;\n"
    "uniform vec2 u_res;\n"
    "uniform vec4 u_rect;\n"
    "varying vec2 v_uv;\n"
    "void main() {\n"
    "  v_uv = a_pos;\n"
    "  vec2 px = u_rect.xy + a_pos * u_rect.zw;\n"
    "  vec2 ndc = (px / u_res) * 2.0 - 1.0;\n"
    "  ndc.y = -ndc.y;\n"
    "  gl_Position = vec4(ndc, 0.0, 1.0);\n"
    "}\n";

static const char *FS_RECT =
    "#ifdef GL_ES\n"
    "precision mediump float;\n"
    "#endif\n"
    "varying vec2 v_uv;\n"
    "uniform vec4 u_rect;\n"
    "uniform float u_radius;\n"
    "uniform vec4 u_top;\n"
    "uniform vec4 u_bot;\n"
    "uniform float u_border_w;\n"
    "uniform vec4 u_border_col;\n"
    "void main() {\n"
    "  vec2 size = u_rect.zw;\n"
    "  vec2 half_sz = size * 0.5;\n"
    "  float r = min(u_radius, min(half_sz.x, half_sz.y));\n"
    "  vec2 p = v_uv * size - half_sz;\n"
    "  vec2 q = abs(p) - (half_sz - vec2(r));\n"
    "  float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;\n"
    "  float aa = 0.85;\n"
    "  float outer_alpha = 1.0 - smoothstep(-aa, aa, dist);\n"
    "  if (outer_alpha <= 0.001) discard;\n"
    "  vec4 fill = mix(u_top, u_bot, v_uv.y);\n"
    "  vec4 col = fill;\n"
    "  if (u_border_w > 0.01 && u_border_col.a > 0.001) {\n"
    "    float inner = smoothstep(-u_border_w - aa, -u_border_w + aa, dist);\n"
    "    float ba = u_border_col.a * inner;\n"
    "    col.rgb = mix(fill.rgb, u_border_col.rgb, ba);\n"
    "    col.a = max(fill.a, ba);\n"
    "  }\n"
    "  gl_FragColor = vec4(col.rgb, col.a * outer_alpha);\n"
    "}\n";

static const char *FS_TEX =
    "#ifdef GL_ES\n"
    "precision mediump float;\n"
    "#endif\n"
    "varying vec2 v_uv;\n"
    "uniform vec4 u_uv;\n"
    "uniform vec4 u_tint;\n"
    "uniform sampler2D u_tex;\n"
    "void main() {\n"
    "  vec2 uv = mix(u_uv.xy, u_uv.zw, v_uv);\n"
    "  vec4 s = texture2D(u_tex, uv);\n"
    "  gl_FragColor = s * u_tint;\n"
    "}\n";

static const char *FS_RADIAL =
    "#ifdef GL_ES\n"
    "precision mediump float;\n"
    "#endif\n"
    "varying vec2 v_uv;\n"
    "uniform vec2 u_center;\n"
    "uniform vec2 u_radii;\n"
    "uniform vec4 u_col;\n"
    "void main() {\n"
    "  vec2 d = (v_uv - u_center) / max(u_radii, vec2(0.001));\n"
    "  float dist = length(d);\n"
    "  float a = clamp(1.0 - dist, 0.0, 1.0);\n"
    "  a = a * a;\n"
    "  gl_FragColor = vec4(u_col.rgb, u_col.a * a);\n"
    "}\n";

static const char *FS_VEIL =
    "#ifdef GL_ES\n"
    "precision mediump float;\n"
    "#endif\n"
    "varying vec2 v_uv;\n"
    "void main() {\n"
    "  float y = v_uv.y;\n"
    "  float from_bot = 1.0 - y;\n"
    "  float bot_a = 0.0;\n"
    "  if (from_bot <= 0.21) {\n"
    "    bot_a = 1.0;\n"
    "  } else if (from_bot <= 0.29) {\n"
    "    bot_a = mix(1.0, 0.84, (from_bot - 0.21) / 0.08);\n"
    "  } else if (from_bot <= 0.40) {\n"
    "    bot_a = mix(0.84, 0.24, (from_bot - 0.29) / 0.11);\n"
    "  } else if (from_bot <= 0.52) {\n"
    "    bot_a = mix(0.24, 0.0, (from_bot - 0.40) / 0.12);\n"
    "  }\n"
    "  float top_a = 0.0;\n"
    "  if (y <= 0.18) {\n"
    "    top_a = mix(0.62, 0.28, y / 0.18);\n"
    "  } else if (y <= 0.34) {\n"
    "    top_a = mix(0.28, 0.0, (y - 0.18) / 0.16);\n"
    "  }\n"
    "  float a = clamp(1.0 - (1.0 - bot_a) * (1.0 - top_a), 0.0, 1.0);\n"
    "  gl_FragColor = vec4(4.0 / 255.0, 5.0 / 255.0, 9.0 / 255.0, a);\n"
    "}\n";

static GLuint compile_shader(GLenum type, const char *src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(sh, sizeof(log), NULL, log);
        fprintf(stderr, "[np_gl] shader compile error: %s\n", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static GLuint link_program(const char *vs_src, const char *fs_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        fprintf(stderr, "[np_gl] program link error: %s\n", log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

np_gl *np_gl_create(int width, int height) {
    np_gl *gl = (np_gl *)calloc(1, sizeof(np_gl));
    if (!gl) return NULL;
    gl->width = width;
    gl->height = height;

    static const float quad_verts[12] = {
        0.0f, 0.0f,
        1.0f, 0.0f,
        0.0f, 1.0f,
        1.0f, 0.0f,
        1.0f, 1.0f,
        0.0f, 1.0f
    };
    glGenBuffers(1, &gl->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, gl->vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad_verts), quad_verts, GL_STATIC_DRAW);

    gl->prog_rect = link_program(VS_QUAD, FS_RECT);
    gl->prog_tex = link_program(VS_QUAD, FS_TEX);
    gl->prog_radial = link_program(VS_QUAD, FS_RADIAL);
    gl->prog_veil = link_program(VS_QUAD, FS_VEIL);

    if (!gl->prog_rect || !gl->prog_tex || !gl->prog_radial || !gl->prog_veil) {
        np_gl_destroy(gl);
        return NULL;
    }

    gl->rect_a_pos = glGetAttribLocation(gl->prog_rect, "a_pos");
    gl->rect_u_res = glGetUniformLocation(gl->prog_rect, "u_res");
    gl->rect_u_rect = glGetUniformLocation(gl->prog_rect, "u_rect");
    gl->rect_u_radius = glGetUniformLocation(gl->prog_rect, "u_radius");
    gl->rect_u_top = glGetUniformLocation(gl->prog_rect, "u_top");
    gl->rect_u_bot = glGetUniformLocation(gl->prog_rect, "u_bot");
    gl->rect_u_border_w = glGetUniformLocation(gl->prog_rect, "u_border_w");
    gl->rect_u_border_col = glGetUniformLocation(gl->prog_rect, "u_border_col");

    gl->tex_a_pos = glGetAttribLocation(gl->prog_tex, "a_pos");
    gl->tex_u_res = glGetUniformLocation(gl->prog_tex, "u_res");
    gl->tex_u_rect = glGetUniformLocation(gl->prog_tex, "u_rect");
    gl->tex_u_uv = glGetUniformLocation(gl->prog_tex, "u_uv");
    gl->tex_u_tint = glGetUniformLocation(gl->prog_tex, "u_tint");
    gl->tex_u_sampler = glGetUniformLocation(gl->prog_tex, "u_tex");

    gl->rad_a_pos = glGetAttribLocation(gl->prog_radial, "a_pos");
    gl->rad_u_res = glGetUniformLocation(gl->prog_radial, "u_res");
    gl->rad_u_rect = glGetUniformLocation(gl->prog_radial, "u_rect");
    gl->rad_u_center = glGetUniformLocation(gl->prog_radial, "u_center");
    gl->rad_u_radii = glGetUniformLocation(gl->prog_radial, "u_radii");
    gl->rad_u_col = glGetUniformLocation(gl->prog_radial, "u_col");

    gl->veil_a_pos = glGetAttribLocation(gl->prog_veil, "a_pos");
    gl->veil_u_res = glGetUniformLocation(gl->prog_veil, "u_res");
    gl->veil_u_rect = glGetUniformLocation(gl->prog_veil, "u_rect");

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    return gl;
}

void np_gl_destroy(np_gl *gl) {
    if (!gl) return;
    if (gl->vbo) glDeleteBuffers(1, &gl->vbo);
    if (gl->prog_rect) glDeleteProgram(gl->prog_rect);
    if (gl->prog_tex) glDeleteProgram(gl->prog_tex);
    if (gl->prog_radial) glDeleteProgram(gl->prog_radial);
    if (gl->prog_veil) glDeleteProgram(gl->prog_veil);
    free(gl);
}

void np_gl_resize(np_gl *gl, int width, int height) {
    if (!gl) return;
    gl->width = width;
    gl->height = height;
    glViewport(0, 0, width, height);
}

void np_gl_begin_frame(np_gl *gl, np_color clear_color) {
    if (!gl) return;
    glViewport(0, 0, gl->width, gl->height);
    glClearColor(clear_color.r, clear_color.g, clear_color.b, clear_color.a);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

np_tex_id np_gl_upload_rgba(const uint8_t *rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0) return 0;
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return (np_tex_id)tex;
}

void np_gl_delete_tex(np_tex_id tex) {
    if (!tex) return;
    GLuint t = (GLuint)tex;
    glDeleteTextures(1, &t);
}

static void bind_quad(np_gl *gl, GLint attr) {
    glBindBuffer(GL_ARRAY_BUFFER, gl->vbo);
    glEnableVertexAttribArray((GLuint)attr);
    glVertexAttribPointer((GLuint)attr, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);
}

void np_gl_draw_rounded_rect(np_gl *gl, np_rect r, float radius,
                             np_color top_col, np_color bot_col,
                             float border_w, np_color border_col) {
    if (!gl || r.w <= 0.0f || r.h <= 0.0f) return;
    glUseProgram(gl->prog_rect);
    glUniform2f(gl->rect_u_res, (float)gl->width, (float)gl->height);
    glUniform4f(gl->rect_u_rect, r.x, r.y, r.w, r.h);
    glUniform1f(gl->rect_u_radius, radius);
    glUniform4f(gl->rect_u_top, top_col.r, top_col.g, top_col.b, top_col.a);
    glUniform4f(gl->rect_u_bot, bot_col.r, bot_col.g, bot_col.b, bot_col.a);
    glUniform1f(gl->rect_u_border_w, border_w);
    glUniform4f(gl->rect_u_border_col, border_col.r, border_col.g, border_col.b, border_col.a);
    bind_quad(gl, gl->rect_a_pos);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void np_gl_draw_tex(np_gl *gl, np_tex_id tex, np_rect dst, np_color tint) {
    if (!gl || !tex || dst.w <= 0.0f || dst.h <= 0.0f || tint.a <= 0.001f) return;
    glUseProgram(gl->prog_tex);
    glUniform2f(gl->tex_u_res, (float)gl->width, (float)gl->height);
    glUniform4f(gl->tex_u_rect, dst.x, dst.y, dst.w, dst.h);
    glUniform4f(gl->tex_u_uv, 0.0f, 0.0f, 1.0f, 1.0f);
    glUniform4f(gl->tex_u_tint, tint.r, tint.g, tint.b, tint.a);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)tex);
    glUniform1i(gl->tex_u_sampler, 0);
    bind_quad(gl, gl->tex_a_pos);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void np_gl_draw_tex_cover(np_gl *gl, np_tex_id tex, int tex_w, int tex_h,
                          np_rect dst, float align_x, float align_y, float alpha) {
    if (!gl || !tex || tex_w <= 0 || tex_h <= 0 || dst.w <= 0.0f || dst.h <= 0.0f || alpha <= 0.001f) {
        return;
    }
    float tex_ar = (float)tex_w / (float)tex_h;
    float dst_ar = dst.w / dst.h;

    float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
    if (tex_ar > dst_ar) {
        float vis_u = dst_ar / tex_ar;
        float slack = 1.0f - vis_u;
        u0 = slack * align_x;
        u1 = u0 + vis_u;
    } else if (tex_ar < dst_ar) {
        float vis_v = tex_ar / dst_ar;
        float slack = 1.0f - vis_v;
        v0 = slack * align_y;
        v1 = v0 + vis_v;
    }

    glUseProgram(gl->prog_tex);
    glUniform2f(gl->tex_u_res, (float)gl->width, (float)gl->height);
    glUniform4f(gl->tex_u_rect, dst.x, dst.y, dst.w, dst.h);
    glUniform4f(gl->tex_u_uv, u0, v0, u1, v1);
    glUniform4f(gl->tex_u_tint, 1.0f, 1.0f, 1.0f, alpha);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)tex);
    glUniform1i(gl->tex_u_sampler, 0);
    bind_quad(gl, gl->tex_a_pos);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void np_gl_draw_radial(np_gl *gl, np_rect dst, float cx_uv, float cy_uv,
                       float rx_uv, float ry_uv, np_color center_col) {
    if (!gl || dst.w <= 0.0f || dst.h <= 0.0f || center_col.a <= 0.001f) return;
    glUseProgram(gl->prog_radial);
    glUniform2f(gl->rad_u_res, (float)gl->width, (float)gl->height);
    glUniform4f(gl->rad_u_rect, dst.x, dst.y, dst.w, dst.h);
    glUniform2f(gl->rad_u_center, cx_uv, cy_uv);
    glUniform2f(gl->rad_u_radii, rx_uv, ry_uv);
    glUniform4f(gl->rad_u_col, center_col.r, center_col.g, center_col.b, center_col.a);
    bind_quad(gl, gl->rad_a_pos);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void np_gl_draw_cinema_veil(np_gl *gl, np_rect screen) {
    if (!gl) return;
    glUseProgram(gl->prog_veil);
    glUniform2f(gl->veil_u_res, (float)gl->width, (float)gl->height);
    glUniform4f(gl->veil_u_rect, screen.x, screen.y, screen.w, screen.h);
    bind_quad(gl, gl->veil_a_pos);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void np_gl_push_scissor(np_gl *gl, np_rect r) {
    if (!gl) return;
    glEnable(GL_SCISSOR_TEST);
    int sy = gl->height - (int)(r.y + r.h);
    if (sy < 0) sy = 0;
    glScissor((int)r.x, sy, (int)r.w, (int)r.h);
}

void np_gl_pop_scissor(np_gl *gl) {
    (void)gl;
    glDisable(GL_SCISSOR_TEST);
}
