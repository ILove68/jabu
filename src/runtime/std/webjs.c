/* jabu/webjs: what <script server> needs from the program. The engine is src/web/engine.c. */
#ifndef JABU_RUNTIME
#include "../editor.h"
#include "../gc.c"
#include "../text.c"
#include "core.c"
#endif

JABU_STD_ERRORS(webjs)

char *jabu_js_island(const char *const texts[6], int line, int *failed);

static const char *jabu_std__webjs__island_raw(const char *html, const char *code, const char *names, const char *data,
                                               const char *functions, const char *file, int64_t line) {
    const char *const texts[6] = { html, code, names, data, functions, file };
    int failed;
    char *result = jabu_js_island(texts, (int)line, &failed);
    const char *copy = result != NULL ? jabu_concat(result, "") : "the JavaScript of the server had no memory";
    free(result);
    jabu_std_ok();
    if (failed) jabu_std_fail(copy);
    return copy;
}

/* A Jabu value written as JSON, by functions the compiler makes for each type. */
typedef struct {
    char *text;
    size_t length;
    size_t capacity;
} JabuJson;

static void jabu_json_add(JabuJson *json, const char *text, size_t length) {
    if (json->length + length + 1 > json->capacity) {
        json->capacity = (json->length + length + 1) * 2;
        char *bigger = realloc(json->text, json->capacity);
        if (bigger == NULL) {
            fprintf(stderr, "out of memory\n");
            exit(1);
        }
        json->text = bigger;
    }
    memcpy(json->text + json->length, text, length);
    json->length += length;
    json->text[json->length] = '\0';
}

static void jabu_json_raw(JabuJson *json, const char *text) {
    jabu_json_add(json, text, strlen(text));
}

static void jabu_json_str(JabuJson *json, const char *text) {
    jabu_json_raw(json, "\"");
    for (const char *p = text; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '"' || c == '\\' || c < 0x20) {
            char escaped[8];
            snprintf(escaped, sizeof(escaped), c < 0x20 ? "\\u%04x" : "\\%c", c);
            jabu_json_raw(json, escaped);
        } else {
            jabu_json_add(json, p, 1);
        }
    }
    jabu_json_raw(json, "\"");
}

/* JavaScript can't hold every digit of a number this big (an id of Discord, for example): it goes as text. */
static void jabu_json_int(JabuJson *json, int64_t value) {
    int big = value > INT64_C(9007199254740991) || value < -INT64_C(9007199254740991);
    char text[32];
    snprintf(text, sizeof(text), big ? "\"%lld\"" : "%lld", (long long)value);
    jabu_json_raw(json, text);
}

static void jabu_json_bool(JabuJson *json, bool value) {
    jabu_json_raw(json, value ? "true" : "false");
}

static const char *jabu_json_end(JabuJson *json) {
    const char *copy = jabu_concat(json->text != NULL ? json->text : "null", "");
    free(json->text);
    return copy;
}
