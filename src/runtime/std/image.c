/* std/image: opens PNG, JPG, BMP, GIF, TGA and PNM, gives the pixels, resizes and saves.
 *
 * Decoding and encoding come from stb_image and stb_image_write by Sean Barrett (public domain,
 * in vendor/). tools/embed_runtime.py pastes them in here, so only programs that import
 * jabu/image carry them.
 *
 * The pixels of an image are one block of RGBA bytes from the garbage collector. Jabu keeps its
 * address in the Image struct as an int, and the collector is conservative, so that int keeps
 * the block alive for as long as the struct is around. */
#ifndef JABU_RUNTIME
#include "../editor.h"
#include "../gc.c"
#include "../text.c"
#include "core.c"
#endif

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_PSD
#define STBI_NO_PIC
#define STBI_ASSERT(x) ((void)0)
#include "vendor/stb_image.h"

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#define STBIW_ASSERT(x) ((void)0)
#include "vendor/stb_image_write.h"

JABU_STD_ERRORS(image)

/* Sizes of the last image opened, read right after load_raw. */
static int64_t jabu_std_image_width = 0;
static int64_t jabu_std_image_height = 0;

static unsigned char *jabu_std_image_bytes(int64_t data) {
    return (unsigned char *)(intptr_t)data;
}

/* A fresh block of width x height RGBA pixels, all of one color. */
static int64_t jabu_std__image__new_raw(int64_t width, int64_t height, int64_t rgba) {
    jabu_std_ok();
    if (width <= 0 || height <= 0 || width > 65535 || height > 65535) {
        jabu_std_fail("the image must be between 1 and 65535 pixels on each side");
        return 0;
    }
    size_t count = (size_t)width * (size_t)height;
    unsigned char *pixels = (unsigned char *)jabu_alloc(count * 4);
    unsigned char color[4] = { (unsigned char)(rgba >> 24), (unsigned char)(rgba >> 16),
                               (unsigned char)(rgba >> 8), (unsigned char)rgba };
    for (size_t i = 0; i < count; i++) memcpy(pixels + i * 4, color, 4);
    return (int64_t)(intptr_t)pixels;
}

static int64_t jabu_std__image__load_raw(const char *path) {
    jabu_std_ok();
    errno = 0;
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        jabu_std_fail(jabu_concat_n(3, "could not open ", path, jabu_std_reason()));
        return 0;
    }
    size_t capacity = 1 << 16;
    size_t length = 0;
    unsigned char *bytes = malloc(capacity);
    for (;;) {
        if (bytes == NULL) break;
        if (length == capacity) {
            capacity *= 2;
            unsigned char *bigger = realloc(bytes, capacity);
            if (bigger == NULL) {
                free(bytes);
                bytes = NULL;
                break;
            }
            bytes = bigger;
        }
        size_t read = fread(bytes + length, 1, capacity - length, file);
        if (read == 0) break;
        length += read;
    }
    fclose(file);
    if (bytes == NULL) {
        jabu_std_fail(jabu_concat("not enough memory to open ", path));
        return 0;
    }

    int width = 0, height = 0, channels = 0;
    unsigned char *decoded = stbi_load_from_memory(bytes, (int)length, &width, &height, &channels, 4);
    free(bytes);
    if (decoded == NULL) {
        const char *why = stbi_failure_reason();
        jabu_std_fail(jabu_concat_n(4, path, " is not an image Jabu can open (", why ? why : "unknown format", ")"));
        return 0;
    }
    size_t size = (size_t)width * (size_t)height * 4;
    unsigned char *pixels = (unsigned char *)jabu_alloc(size);
    memcpy(pixels, decoded, size);
    stbi_image_free(decoded);
    jabu_std_image_width = width;
    jabu_std_image_height = height;
    return (int64_t)(intptr_t)pixels;
}

static int64_t jabu_std__image__width_raw(void) { return jabu_std_image_width; }
static int64_t jabu_std__image__height_raw(void) { return jabu_std_image_height; }

/* One pixel as 0xRRGGBBAA. */
static int64_t jabu_std__image__get_raw(int64_t data, int64_t width, int64_t x, int64_t y) {
    const unsigned char *p = jabu_std_image_bytes(data) + ((size_t)y * (size_t)width + (size_t)x) * 4;
    return ((int64_t)p[0] << 24) | ((int64_t)p[1] << 16) | ((int64_t)p[2] << 8) | (int64_t)p[3];
}

static void jabu_std__image__set_raw(int64_t data, int64_t width, int64_t x, int64_t y, int64_t rgba) {
    unsigned char *p = jabu_std_image_bytes(data) + ((size_t)y * (size_t)width + (size_t)x) * 4;
    p[0] = (unsigned char)(rgba >> 24);
    p[1] = (unsigned char)(rgba >> 16);
    p[2] = (unsigned char)(rgba >> 8);
    p[3] = (unsigned char)rgba;
}

static int64_t jabu_std__image__copy_raw(int64_t data, int64_t width, int64_t height) {
    size_t size = (size_t)width * (size_t)height * 4;
    unsigned char *copy = (unsigned char *)jabu_alloc(size);
    memcpy(copy, jabu_std_image_bytes(data), size);
    return (int64_t)(intptr_t)copy;
}

/* Resizes by averaging every source pixel that falls in each new pixel (a box filter): good for
 * making things smaller, which is what thumbnails and palettes need. Growing repeats pixels. */
static int64_t jabu_std__image__resize_raw(int64_t data, int64_t width, int64_t height, int64_t to_width, int64_t to_height) {
    jabu_std_ok();
    if (to_width <= 0 || to_height <= 0 || to_width > 65535 || to_height > 65535) {
        jabu_std_fail("the new size must be between 1 and 65535 pixels on each side");
        return 0;
    }
    const unsigned char *src = jabu_std_image_bytes(data);
    unsigned char *out = (unsigned char *)jabu_alloc((size_t)to_width * (size_t)to_height * 4);
    for (int64_t y = 0; y < to_height; y++) {
        int64_t y0 = y * height / to_height;
        int64_t y1 = (y + 1) * height / to_height;
        if (y1 <= y0) y1 = y0 + 1;
        for (int64_t x = 0; x < to_width; x++) {
            int64_t x0 = x * width / to_width;
            int64_t x1 = (x + 1) * width / to_width;
            if (x1 <= x0) x1 = x0 + 1;
            uint64_t sum[4] = { 0, 0, 0, 0 };
            for (int64_t sy = y0; sy < y1; sy++) {
                const unsigned char *row = src + ((size_t)sy * (size_t)width + (size_t)x0) * 4;
                for (int64_t sx = x0; sx < x1; sx++, row += 4) {
                    sum[0] += row[0];
                    sum[1] += row[1];
                    sum[2] += row[2];
                    sum[3] += row[3];
                }
            }
            uint64_t n = (uint64_t)((y1 - y0) * (x1 - x0));
            unsigned char *p = out + ((size_t)y * (size_t)to_width + (size_t)x) * 4;
            for (int c = 0; c < 4; c++) p[c] = (unsigned char)((sum[c] + n / 2) / n);
        }
    }
    return (int64_t)(intptr_t)out;
}

/* The part of the image from (x, y), width x height. The caller keeps it inside the image. */
static int64_t jabu_std__image__crop_raw(int64_t data, int64_t width, int64_t x, int64_t y, int64_t to_width, int64_t to_height) {
    const unsigned char *src = jabu_std_image_bytes(data);
    unsigned char *out = (unsigned char *)jabu_alloc((size_t)to_width * (size_t)to_height * 4);
    for (int64_t row = 0; row < to_height; row++) {
        memcpy(out + (size_t)row * (size_t)to_width * 4,
               src + ((size_t)(y + row) * (size_t)width + (size_t)x) * 4, (size_t)to_width * 4);
    }
    return (int64_t)(intptr_t)out;
}

static void jabu_std_image_to_file(void *context, void *data, int size) {
    FILE *file = context;
    if (fwrite(data, 1, (size_t)size, file) != (size_t)size) jabu_std_fail("could not write the whole image");
}

static bool jabu_std_image_ends_with(const char *text, const char *end) {
    size_t a = strlen(text), b = strlen(end);
    if (b > a) return false;
    for (size_t i = 0; i < b; i++) {
        char c = text[a - b + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != end[i]) return false;
    }
    return true;
}

/* Saves as PNG, JPG (quality 1 to 100) or BMP, by the end of the name. */
static void jabu_std__image__save_raw(int64_t data, int64_t width, int64_t height, const char *path, int64_t quality) {
    jabu_std_ok();
    int kind = jabu_std_image_ends_with(path, ".png") ? 1
             : jabu_std_image_ends_with(path, ".jpg") || jabu_std_image_ends_with(path, ".jpeg") ? 2
             : jabu_std_image_ends_with(path, ".bmp") ? 3 : 0;
    if (kind == 0) {
        jabu_std_fail(jabu_concat_n(3, "can't save ", path, ": the name must end in .png, .jpg or .bmp"));
        return;
    }
    errno = 0;
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        jabu_std_fail(jabu_concat_n(3, "could not write ", path, jabu_std_reason()));
        return;
    }
    const unsigned char *pixels = jabu_std_image_bytes(data);
    int ok = kind == 1 ? stbi_write_png_to_func(jabu_std_image_to_file, file, (int)width, (int)height, 4, pixels, (int)width * 4)
           : kind == 2 ? stbi_write_jpg_to_func(jabu_std_image_to_file, file, (int)width, (int)height, 4, pixels, (int)(quality < 1 ? 1 : quality > 100 ? 100 : quality))
           : stbi_write_bmp_to_func(jabu_std_image_to_file, file, (int)width, (int)height, 4, pixels);
    if (fclose(file) != 0 || !ok) {
        if (!jabu_std_failed) jabu_std_fail(jabu_concat("could not write ", path));
    }
}
