/* std/json: the two things JSON needs that Jabu text can't do yet. */
#ifndef JABU_RUNTIME
#include "../editor.h"
#include "../gc.c"
#include "../text.c"
#include "core.c"
#endif


/* The character of a Unicode code point, as UTF-8 text. */
static const char *jabu_std__json__char_of(int64_t code) {
    char *out = jabu_alloc(5);
    if (code < 0 || code > 0x10FFFF) code = 0xFFFD;
    if (code < 0x80) {
        out[0] = (char)code;
        out[1] = '\0';
    } else if (code < 0x800) {
        out[0] = (char)(0xC0 | (code >> 6));
        out[1] = (char)(0x80 | (code & 0x3F));
        out[2] = '\0';
    } else if (code < 0x10000) {
        out[0] = (char)(0xE0 | (code >> 12));
        out[1] = (char)(0x80 | ((code >> 6) & 0x3F));
        out[2] = (char)(0x80 | (code & 0x3F));
        out[3] = '\0';
    } else {
        out[0] = (char)(0xF0 | (code >> 18));
        out[1] = (char)(0x80 | ((code >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((code >> 6) & 0x3F));
        out[3] = (char)(0x80 | (code & 0x3F));
        out[4] = '\0';
    }
    return out;
}

static int64_t jabu_std__json__hex(const char *text) {
    return (int64_t)strtoll(text, NULL, 16);
}
