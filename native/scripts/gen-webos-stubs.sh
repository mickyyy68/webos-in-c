#!/usr/bin/env bash
set -euo pipefail

# Generates minimal ARMv7 EABI5 softfp link-time shared library stubs (.so)
# and minimal headers matching the exact SONAMEs present in /usr/lib on LG webOS 25:
#   - libSDL2-2.0.so.0       (0.14.0)
#   - libGLESv2.so.2         (2.0.0)
#   - libSDL2_image-2.0.so.0 (0.0.1)
#   - libSDL2_ttf-2.0.so.0   (0.14.0)
#
# These stubs are ONLY used at link time on the build host; at runtime on the TV,
# the dynamic linker (/lib/ld-linux.so.3) loads the real /usr/lib/*.so files.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
STUB_DIR="$ROOT_DIR/build/webos-stubs"
INC_DIR="$STUB_DIR/include"
LIB_DIR="$STUB_DIR/lib"

mkdir -p "$INC_DIR/GLES2" "$LIB_DIR"

ZIG_CC=(zig cc -target arm-linux-gnueabi.2.35 -mcpu=cortex_a55 -mfloat-abi=softfp -shared -fPIC)

# 1. Minimal GLES2/gl2.h (only standard OpenGL ES 2.0 types/constants/functions)
cat > "$INC_DIR/GLES2/gl2.h" <<'EOF'
#ifndef NP_WEBOS_GLES2_H
#define NP_WEBOS_GLES2_H
#include <stdint.h>
typedef unsigned int GLenum;
typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
typedef signed char GLbyte;
typedef short GLshort;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLubyte;
typedef unsigned short GLushort;
typedef unsigned int GLuint;
typedef float GLfloat;
typedef float GLclampf;
typedef intptr_t GLintptr;
typedef intptr_t GLsizeiptr;
typedef char GLchar;

#define GL_FALSE 0
#define GL_TRUE  1
#define GL_TRIANGLES 0x0004
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_CULL_FACE 0x0B44
#define GL_DEPTH_TEST 0x0B71
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_TEST 0x0C11
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_TEXTURE_2D 0x0DE1
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FLOAT 0x1406
#define GL_RGBA 0x1908
#define GL_LINEAR 0x2601
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_COLOR_BUFFER_BIT 0x00004000
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_TEXTURE0 0x84C0
#define GL_ARRAY_BUFFER 0x8892
#define GL_STATIC_DRAW 0x88E4
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82

void glActiveTexture(GLenum texture);
void glAttachShader(GLuint program, GLuint shader);
void glBindBuffer(GLenum target, GLuint buffer);
void glBindTexture(GLenum target, GLuint texture);
void glBlendFunc(GLenum sfactor, GLenum dfactor);
void glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage);
void glClear(GLbitfield mask);
void glClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a);
void glCompileShader(GLuint shader);
GLuint glCreateProgram(void);
GLuint glCreateShader(GLenum type);
void glDeleteBuffers(GLsizei n, const GLuint *buffers);
void glDeleteProgram(GLuint program);
void glDeleteShader(GLuint shader);
void glDeleteTextures(GLsizei n, const GLuint *textures);
void glDisable(GLenum cap);
void glDrawArrays(GLenum mode, GLint first, GLsizei count);
void glEnable(GLenum cap);
void glEnableVertexAttribArray(GLuint index);
void glGenBuffers(GLsizei n, GLuint *buffers);
void glGenTextures(GLsizei n, GLuint *textures);
GLint glGetAttribLocation(GLuint program, const GLchar *name);
void glGetProgramiv(GLuint program, GLenum pname, GLint *params);
void glGetProgramInfoLog(GLuint program, GLsizei bufsize, GLsizei *length, GLchar *infolog);
void glGetShaderiv(GLuint shader, GLenum pname, GLint *params);
void glGetShaderInfoLog(GLuint shader, GLsizei bufsize, GLsizei *length, GLchar *infolog);
GLint glGetUniformLocation(GLuint program, const GLchar *name);
void glLinkProgram(GLuint program);
void glPixelStorei(GLenum pname, GLint param);
void glScissor(GLint x, GLint y, GLsizei width, GLsizei height);
void glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length);
void glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void *pixels);
void glTexParameteri(GLenum target, GLenum pname, GLint param);
void glUniform1f(GLint location, GLfloat x);
void glUniform1i(GLint location, GLint x);
void glUniform2f(GLint location, GLfloat x, GLfloat y);
void glUniform4f(GLint location, GLfloat x, GLfloat y, GLfloat z, GLfloat w);
void glUseProgram(GLuint program);
void glVertexAttribPointer(GLuint indx, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *ptr);
void glViewport(GLint x, GLint y, GLsizei width, GLsizei height);
#endif
EOF

# 2. Minimal SDL_image.h and SDL_ttf.h (opaque ABI matching webOS 25 TV)
cat > "$INC_DIR/SDL_image.h" <<'EOF'
#ifndef NP_WEBOS_SDL_IMAGE_H
#define NP_WEBOS_SDL_IMAGE_H
#include <SDL.h>
#define IMG_INIT_JPG 0x00000001
#define IMG_INIT_PNG 0x00000002
int IMG_Init(int flags);
void IMG_Quit(void);
SDL_Surface *IMG_Load(const char *file);
#endif
EOF

cat > "$INC_DIR/SDL_ttf.h" <<'EOF'
#ifndef NP_WEBOS_SDL_TTF_H
#define NP_WEBOS_SDL_TTF_H
#include <SDL.h>
typedef struct _TTF_Font TTF_Font;
int TTF_Init(void);
void TTF_Quit(void);
TTF_Font *TTF_OpenFont(const char *file, int ptsize);
void TTF_CloseFont(TTF_Font *font);
int TTF_FontHeight(const TTF_Font *font);
int TTF_FontAscent(const TTF_Font *font);
int TTF_GlyphMetrics(TTF_Font *font, Uint16 ch, int *minx, int *maxx, int *miny, int *maxy, int *advance);
SDL_Surface *TTF_RenderGlyph_Blended(TTF_Font *font, Uint16 ch, SDL_Color fg);
SDL_Surface *TTF_RenderUTF8_Blended(TTF_Font *font, const char *text, SDL_Color fg);
int TTF_SizeUTF8(TTF_Font *font, const char *text, int *w, int *h);
#endif
EOF

# 3. Compile stub .so libraries with exact SONAMEs matching /usr/lib on TV
cat > "$STUB_DIR/stub_sdl2.c" <<'EOF'
void SDL_Init(void) {}
void SDL_Quit(void) {}
void SDL_GetError(void) {}
void SDL_SetHint(void) {}
void SDL_GetBasePath(void) {}
void SDL_free(void) {}
void SDL_GL_SetAttribute(void) {}
void SDL_CreateWindow(void) {}
void SDL_DestroyWindow(void) {}
void SDL_GL_CreateContext(void) {}
void SDL_GL_DeleteContext(void) {}
void SDL_GL_SetSwapInterval(void) {}
void SDL_GL_GetDrawableSize(void) {}
void SDL_GL_SwapWindow(void) {}
void SDL_PollEvent(void) {}
void SDL_WaitEventTimeout(void) {}
void SDL_GetTicks(void) {}
void SDL_ConvertSurfaceFormat(void) {}
void SDL_FreeSurface(void) {}
EOF
"${ZIG_CC[@]}" -Wl,-soname,libSDL2-2.0.so.0 -o "$LIB_DIR/libSDL2.so" "$STUB_DIR/stub_sdl2.c"

cat > "$STUB_DIR/stub_gles2.c" <<'EOF'
void glActiveTexture(void) {}
void glAttachShader(void) {}
void glBindBuffer(void) {}
void glBindTexture(void) {}
void glBlendFunc(void) {}
void glBufferData(void) {}
void glClear(void) {}
void glClearColor(void) {}
void glCompileShader(void) {}
void glCreateProgram(void) {}
void glCreateShader(void) {}
void glDeleteBuffers(void) {}
void glDeleteProgram(void) {}
void glDeleteShader(void) {}
void glDeleteTextures(void) {}
void glDisable(void) {}
void glDrawArrays(void) {}
void glEnable(void) {}
void glEnableVertexAttribArray(void) {}
void glGenBuffers(void) {}
void glGenTextures(void) {}
void glGetAttribLocation(void) {}
void glGetProgramiv(void) {}
void glGetProgramInfoLog(void) {}
void glGetShaderiv(void) {}
void glGetShaderInfoLog(void) {}
void glGetUniformLocation(void) {}
void glLinkProgram(void) {}
void glPixelStorei(void) {}
void glScissor(void) {}
void glShaderSource(void) {}
void glTexImage2D(void) {}
void glTexParameteri(void) {}
void glUniform1f(void) {}
void glUniform1i(void) {}
void glUniform2f(void) {}
void glUniform4f(void) {}
void glUseProgram(void) {}
void glVertexAttribPointer(void) {}
void glViewport(void) {}
EOF
"${ZIG_CC[@]}" -Wl,-soname,libGLESv2.so.2 -o "$LIB_DIR/libGLESv2.so" "$STUB_DIR/stub_gles2.c"

cat > "$STUB_DIR/stub_img.c" <<'EOF'
void IMG_Init(void) {}
void IMG_Quit(void) {}
void IMG_Load(void) {}
EOF
"${ZIG_CC[@]}" -Wl,-soname,libSDL2_image-2.0.so.0 -o "$LIB_DIR/libSDL2_image.so" "$STUB_DIR/stub_img.c"

cat > "$STUB_DIR/stub_ttf.c" <<'EOF'
void TTF_Init(void) {}
void TTF_Quit(void) {}
void TTF_OpenFont(void) {}
void TTF_CloseFont(void) {}
void TTF_FontHeight(void) {}
void TTF_FontAscent(void) {}
void TTF_GlyphMetrics(void) {}
void TTF_RenderGlyph_Blended(void) {}
void TTF_RenderUTF8_Blended(void) {}
void TTF_SizeUTF8(void) {}
EOF
"${ZIG_CC[@]}" -Wl,-soname,libSDL2_ttf-2.0.so.0 -o "$LIB_DIR/libSDL2_ttf.so" "$STUB_DIR/stub_ttf.c"

# 4. Minimal opaque Luna Service 2 + GLib stubs (matching TV /usr/lib SONAMEs)
cat > "$INC_DIR/np_ls2_abi.h" <<'EOF'
#ifndef NP_LS2_ABI_H
#define NP_LS2_ABI_H
#include <stdbool.h>
#include <stdint.h>

typedef struct LSHandle LSHandle;
typedef struct LSMessage LSMessage;
typedef unsigned long LSMessageToken;
typedef struct { unsigned char _opaque[128]; } LSError;
typedef bool (*LSFilterFunc)(LSHandle *sh, LSMessage *reply, void *ctx);

void LSErrorInit(LSError *error);
void LSErrorFree(LSError *error);
bool LSRegister(const char *name, LSHandle **sh, LSError *lserror);
bool LSRegisterApplicationService(const char *name, const char *app_id, LSHandle **sh, LSError *lserror);
bool LSUnregister(LSHandle *sh, LSError *lserror);
bool LSCallOneReply(LSHandle *sh, const char *uri, const char *payload,
                    LSFilterFunc callback, void *ctx, LSMessageToken *ret_token, LSError *lserror);
const char *LSMessageGetPayload(LSMessage *message);

typedef struct _GMainContext GMainContext;
typedef struct _GMainLoop GMainLoop;
typedef int gboolean;
typedef int (*GSourceFunc)(void *user_data);

GMainContext *g_main_context_new(void);
void g_main_context_unref(GMainContext *context);
GMainLoop *g_main_loop_new(GMainContext *context, gboolean is_running);
void g_main_loop_run(GMainLoop *loop);
void g_main_loop_quit(GMainLoop *loop);
void g_main_loop_unref(GMainLoop *loop);
void g_main_context_invoke(GMainContext *context, GSourceFunc function, void *data);

bool LSGmainContextAttach(LSHandle *sh, GMainContext *context, LSError *lserror);
#endif
EOF

cat > "$STUB_DIR/stub_ls2.c" <<'EOF'
void LSErrorInit(void) {}
void LSErrorFree(void) {}
void LSRegister(void) {}
void LSRegisterApplicationService(void) {}
void LSUnregister(void) {}
void LSCallOneReply(void) {}
void LSMessageGetPayload(void) {}
void LSGmainContextAttach(void) {}
EOF
"${ZIG_CC[@]}" -Wl,-soname,libluna-service2.so.3 -o "$LIB_DIR/libluna-service2.so" "$STUB_DIR/stub_ls2.c"

cat > "$STUB_DIR/stub_glib.c" <<'EOF'
void g_main_context_new(void) {}
void g_main_context_unref(void) {}
void g_main_loop_new(void) {}
void g_main_loop_run(void) {}
void g_main_loop_quit(void) {}
void g_main_loop_unref(void) {}
void g_main_context_invoke(void) {}
EOF
"${ZIG_CC[@]}" -Wl,-soname,libglib-2.0.so.0 -o "$LIB_DIR/libglib-2.0.so" "$STUB_DIR/stub_glib.c"

echo "Generated webOS link stubs in $LIB_DIR"
