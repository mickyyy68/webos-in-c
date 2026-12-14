#include "np_image.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef NP_PLATFORM_WEBOS

#include <SDL.h>
#include <SDL_image.h>

bool np_image_init(void) {
    int flags = IMG_INIT_JPG | IMG_INIT_PNG;
    int got = IMG_Init(flags);
    return (got & flags) != 0;
}

void np_image_quit(void) {
    IMG_Quit();
}

bool np_image_load(const char *path, np_image *out) {
    if (!path || !path[0] || !out) return false;
    memset(out, 0, sizeof(*out));

    SDL_Surface *surf = IMG_Load(path);
    if (!surf) return false;

    SDL_Surface *rgba = SDL_ConvertSurfaceFormat(surf, SDL_PIXELFORMAT_ABGR8888, 0);
    SDL_FreeSurface(surf);
    if (!rgba) return false;

    size_t row_bytes = (size_t)rgba->w * 4;
    uint8_t *pixels = (uint8_t *)malloc(row_bytes * (size_t)rgba->h);
    if (!pixels) {
        SDL_FreeSurface(rgba);
        return false;
    }

    for (int y = 0; y < rgba->h; y++) {
        memcpy(pixels + (size_t)y * row_bytes,
               (const uint8_t *)rgba->pixels + (size_t)y * (size_t)rgba->pitch,
               row_bytes);
    }

    out->width = rgba->w;
    out->height = rgba->h;
    out->rgba = pixels;
    SDL_FreeSurface(rgba);
    return true;
}

#else /* macOS / desktop: use libjpeg + libpng directly */

#include <jpeglib.h>
#include <png.h>
#include <setjmp.h>

bool np_image_init(void) { return true; }
void np_image_quit(void) {}

typedef struct {
    struct jpeg_error_mgr pub;
    jmp_buf env;
} np_jpeg_err;

static void np_jpeg_error_exit(j_common_ptr cinfo) {
    np_jpeg_err *err = (np_jpeg_err *)cinfo->err;
    longjmp(err->env, 1);
}

static bool load_jpeg(FILE *fp, np_image *out) {
    struct jpeg_decompress_struct cinfo;
    np_jpeg_err jerr;

    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = np_jpeg_error_exit;
    if (setjmp(jerr.env)) {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }

    jpeg_create_decompress(&cinfo);
    jpeg_stdio_src(&cinfo, fp);
    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }

    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);

    int w = (int)cinfo.output_width;
    int h = (int)cinfo.output_height;
    uint8_t *rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4);
    uint8_t *row = (uint8_t *)malloc((size_t)w * 3);
    if (!rgba || !row) {
        free(rgba);
        free(row);
        jpeg_destroy_decompress(&cinfo);
        return false;
    }

    while ((int)cinfo.output_scanline < h) {
        int y = (int)cinfo.output_scanline;
        JSAMPROW ptr = row;
        jpeg_read_scanlines(&cinfo, &ptr, 1);
        uint8_t *dst = rgba + (size_t)y * (size_t)w * 4;
        for (int x = 0; x < w; x++) {
            dst[x * 4 + 0] = row[x * 3 + 0];
            dst[x * 4 + 1] = row[x * 3 + 1];
            dst[x * 4 + 2] = row[x * 3 + 2];
            dst[x * 4 + 3] = 255;
        }
    }

    free(row);
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);

    out->width = w;
    out->height = h;
    out->rgba = rgba;
    return true;
}

static bool load_png(FILE *fp, np_image *out) {
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) return false;
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_read_struct(&png, NULL, NULL);
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, NULL);
        return false;
    }

    png_init_io(png, fp);
    png_read_info(png, info);

    int w = (int)png_get_image_width(png, info);
    int h = (int)png_get_image_height(png, info);
    png_byte color_type = png_get_color_type(png, info);
    png_byte bit_depth = png_get_bit_depth(png, info);

    if (bit_depth == 16) png_set_strip_16(png);
    if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_GRAY ||
        color_type == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
    }
    if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    png_read_update_info(png, info);

    uint8_t *rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4);
    png_bytep *rows = (png_bytep *)malloc((size_t)h * sizeof(png_bytep));
    if (!rgba || !rows) {
        free(rgba);
        free(rows);
        png_destroy_read_struct(&png, &info, NULL);
        return false;
    }
    for (int y = 0; y < h; y++) {
        rows[y] = rgba + (size_t)y * (size_t)w * 4;
    }

    png_read_image(png, rows);
    free(rows);
    png_destroy_read_struct(&png, &info, NULL);

    out->width = w;
    out->height = h;
    out->rgba = rgba;
    return true;
}

bool np_image_load(const char *path, np_image *out) {
    if (!path || !path[0] || !out) return false;
    memset(out, 0, sizeof(*out));

    FILE *fp = fopen(path, "rb");
    if (!fp) return false;

    uint8_t sig[8] = {0};
    size_t n = fread(sig, 1, sizeof(sig), fp);
    rewind(fp);

    bool ok = false;
    if (n >= 8 && png_sig_cmp(sig, 0, 8) == 0) {
        ok = load_png(fp, out);
    } else if (n >= 2 && sig[0] == 0xFF && sig[1] == 0xD8) {
        ok = load_jpeg(fp, out);
    }

    fclose(fp);
    return ok;
}

#endif

void np_image_free(np_image *img) {
    if (!img) return;
    free(img->rgba);
    img->rgba = NULL;
    img->width = 0;
    img->height = 0;
}
