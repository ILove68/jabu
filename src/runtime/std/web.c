/* jabu/web: the version and the size of the files of public/. */
#ifndef JABU_RUNTIME
#include "../editor.h"
#include "../gc.c"
#include "../text.c"
#include "core.c"
#endif

#include <sys/stat.h>

/* A number that changes when the file does, or -1 when there is no such file. */
static int64_t jabu_std__web__version_raw(const char *path) {
    struct stat info;
    if (stat(path, &info) != 0 || (info.st_mode & S_IFMT) != S_IFREG) return -1;
    return ((int64_t)info.st_mtime * 1000003 + (int64_t)info.st_size) & INT64_C(0x7fffffffffff);
}

static uint32_t jabu_web_big(const unsigned char *p, int bytes) {
    uint32_t value = 0;
    for (int i = 0; i < bytes; i++) value = value << 8 | p[i];
    return value;
}

static uint32_t jabu_web_little(const unsigned char *p, int bytes) {
    uint32_t value = 0;
    for (int i = bytes - 1; i >= 0; i--) value = value << 8 | p[i];
    return value;
}

/* 1 when the photo is shown lying on its side: phones save it that way and say so in the EXIF. */
static int jabu_web_sideways(const unsigned char *p, size_t size) {
    if (size < 14 || memcmp(p, "Exif\0\0", 6) != 0) return 0;
    p += 6;
    size -= 6;
    uint32_t (*read)(const unsigned char *, int) = p[0] == 'M' ? jabu_web_big : jabu_web_little;
    size_t at = read(p + 4, 4);
    if (at > size || size - at < 2) return 0;
    uint32_t count = read(p + at, 2);
    at += 2;
    for (uint32_t i = 0; i < count && size - at >= 12; i++, at += 12) {
        if (read(p + at, 2) == 0x0112) {
            uint32_t orientation = read(p + at + 8, 2);
            return orientation >= 5 && orientation <= 8;
        }
    }
    return 0;
}

static void jabu_web_jpeg(FILE *file, int64_t *width, int64_t *height) {
    int sideways = 0;
    unsigned char head[8];
    if (fseek(file, 2, SEEK_SET) != 0) return;
    while (fread(head, 1, 2, file) == 2 && head[0] == 0xFF) {
        while (head[1] == 0xFF) {
            int next = fgetc(file);
            if (next == EOF) return;
            head[1] = (unsigned char)next;
        }
        if (fread(head + 2, 1, 2, file) != 2) return;
        long length = (long)jabu_web_big(head + 2, 2) - 2;
        if (length < 0 || head[1] == 0xDA || head[1] == 0xD9) return;
        int is_size = head[1] >= 0xC0 && head[1] <= 0xCF && head[1] != 0xC4 && head[1] != 0xC8 && head[1] != 0xCC;
        if (is_size) {
            unsigned char size[5];
            if (fread(size, 1, 5, file) != 5) return;
            *height = jabu_web_big(size + 1, 2);
            *width = jabu_web_big(size + 3, 2);
            if (sideways) {
                int64_t swap = *width;
                *width = *height;
                *height = swap;
            }
            return;
        }
        if (head[1] == 0xE1) {
            static unsigned char exif[65536];
            if (fread(exif, 1, (size_t)length, file) != (size_t)length) return;
            sideways |= jabu_web_sideways(exif, (size_t)length);
        } else if (fseek(file, length, SEEK_CUR) != 0) {
            return;
        }
    }
}

/* "640 480", read from the start of a PNG, JPG, GIF or WebP; "" for the others. */
static const char *jabu_std__web__size_raw(const char *path) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) return "";
    unsigned char p[30] = { 0 };
    size_t got = fread(p, 1, sizeof(p), file);
    int64_t width = 0, height = 0;
    if (got >= 24 && memcmp(p, "\x89PNG\r\n\x1a\n", 8) == 0) {
        width = jabu_web_big(p + 16, 4);
        height = jabu_web_big(p + 20, 4);
    } else if (got >= 10 && memcmp(p, "GIF8", 4) == 0) {
        width = jabu_web_little(p + 6, 2);
        height = jabu_web_little(p + 8, 2);
    } else if (got == 30 && memcmp(p, "RIFF", 4) == 0 && memcmp(p + 8, "WEBP", 4) == 0) {
        if (memcmp(p + 12, "VP8 ", 4) == 0) {
            width = jabu_web_little(p + 26, 2) & 0x3FFF;
            height = jabu_web_little(p + 28, 2) & 0x3FFF;
        } else if (memcmp(p + 12, "VP8L", 4) == 0) {
            uint32_t bits = jabu_web_little(p + 21, 4);
            width = (bits & 0x3FFF) + 1;
            height = (bits >> 14 & 0x3FFF) + 1;
        } else if (memcmp(p + 12, "VP8X", 4) == 0) {
            width = (int64_t)jabu_web_little(p + 24, 3) + 1;
            height = (int64_t)jabu_web_little(p + 27, 3) + 1;
        }
    } else if (got >= 4 && p[0] == 0xFF && p[1] == 0xD8) {
        jabu_web_jpeg(file, &width, &height);
    }
    fclose(file);
    if (width <= 0 || height <= 0) return "";
    return jabu_concat(jabu_int_str(width), jabu_concat(" ", jabu_int_str(height)));
}

static const char jabu_web_client[] =
JABU_JS(client.js)
;

/* The JavaScript of the browser, for the pages with <script server>. */
static const char *jabu_std__web__client_raw(void) {
    return jabu_web_client;
}
