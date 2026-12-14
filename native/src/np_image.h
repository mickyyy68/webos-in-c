#ifndef NP_IMAGE_H
#define NP_IMAGE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int width;
    int height;
    uint8_t *rgba; /* width * height * 4 bytes, freed via np_image_free */
} np_image;

bool np_image_init(void);
void np_image_quit(void);

bool np_image_load(const char *path, np_image *out);
void np_image_free(np_image *img);

#endif
