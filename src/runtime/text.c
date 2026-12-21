/* Text functions used by the methods of str. Positions count characters (UTF-8 code points),
 * like .length, so "olá".slice(0, 2) is "ol". */
#ifndef JABU_RUNTIME
#include "editor.h"
#endif


static size_t jabu_utf8_offset(const char *s, int64_t index) {
    size_t offset = 0;
    int64_t count = 0;
    while (s[offset] != '\0' && count < index) {
        offset++;
        while ((s[offset] & 0xC0) == 0x80) offset++;
        count++;
    }
    return offset;
}

static int64_t jabu_utf8_count(const char *s, size_t bytes) {
    int64_t count = 0;
    for (size_t i = 0; i < bytes && s[i] != '\0'; i++) {
        if ((s[i] & 0xC0) != 0x80) count++;
    }
    return count;
}

static const char *jabu_str_slice(const char *s, int64_t start, int64_t end) {
    int64_t length = jabu_utf8_count(s, strlen(s));
    if (start < 0) start = 0;
    if (end > length) end = length;
    if (end <= start) return "";
    size_t from = jabu_utf8_offset(s, start);
    size_t to = from + jabu_utf8_offset(s + from, end - start);
    char *result = jabu_alloc(to - from + 1);
    memcpy(result, s + from, to - from);
    result[to - from] = '\0';
    return result;
}

static bool jabu_str_starts_with(const char *s, const char *prefix) {
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

static bool jabu_str_ends_with(const char *s, const char *suffix) {
    size_t a = strlen(s);
    size_t b = strlen(suffix);
    return b <= a && memcmp(s + a - b, suffix, b) == 0;
}

static const char *jabu_str_replace(const char *s, const char *old, const char *new_text) {
    size_t old_length = strlen(old);
    if (old_length == 0) return s;
    size_t new_length = strlen(new_text);
    size_t count = 0;
    for (const char *p = strstr(s, old); p != NULL; p = strstr(p + old_length, old)) count++;
    if (count == 0) return s;
    size_t size = strlen(s) + count * new_length - count * old_length;
    char *result = jabu_alloc(size + 1);
    char *out = result;
    const char *p = s;
    for (const char *found = strstr(p, old); found != NULL; found = strstr(p, old)) {
        memcpy(out, p, (size_t)(found - p));
        out += found - p;
        memcpy(out, new_text, new_length);
        out += new_length;
        p = found + old_length;
    }
    strcpy(out, p);
    return result;
}

static const char *jabu_str_repeat(const char *s, int64_t times) {
    if (times <= 0) return "";
    size_t length = strlen(s);
    if (length > 0 && (uint64_t)times > (SIZE_MAX / 2) / length) jabu_panic("text too long to repeat");
    char *result = jabu_alloc(length * (size_t)times + 1);
    for (int64_t i = 0; i < times; i++) memcpy(result + (size_t)i * length, s, length);
    result[length * (size_t)times] = '\0';
    return result;
}

/* The position (in characters) of the first match, or -1. */
static int64_t jabu_str_find(const char *s, const char *part) {
    const char *found = strstr(s, part);
    return found == NULL ? -1 : jabu_utf8_count(s, (size_t)(found - s));
}

/* Reads a whole number; sets *ok to false when the text is not one. */
static int64_t jabu_str_to_int(const char *s, bool *ok) {
    const char *p = s;
    while (*p == ' ' || *p == '\t') p++;
    bool negative = false;
    if (*p == '-' || *p == '+') negative = *p++ == '-';
    if (*p < '0' || *p > '9') {
        *ok = false;
        return 0;
    }
    uint64_t value = 0;
    for (; *p >= '0' && *p <= '9'; p++) {
        uint64_t digit = (uint64_t)(*p - '0');
        if (value > (UINT64_MAX - digit) / 10) {
            *ok = false;
            return 0;
        }
        value = value * 10 + digit;
    }
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '\0' || value > (uint64_t)INT64_MAX + (negative ? 1 : 0)) {
        *ok = false;
        return 0;
    }
    *ok = true;
    return negative ? (int64_t)(0 - value) : (int64_t)value;
}

/* Copies part of a text into a new text. */
static const char *jabu_str_part(const char *start, size_t length) {
    char *result = jabu_alloc(length + 1);
    memcpy(result, start, length);
    result[length] = '\0';
    return result;
}

/* The length of the character starting at s, in bytes. */
static size_t jabu_utf8_char(const char *s) {
    size_t length = 1;
    while ((s[length] & 0xC0) == 0x80) length++;
    return length;
}
