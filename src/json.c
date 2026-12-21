#include "json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *p;
    int line;
    char *error;
    size_t error_size;
    int failed;
    int depth;
} Reader;

static void fail(Reader *reader, const char *message) {
    if (reader->failed) return;
    reader->failed = 1;
    snprintf(reader->error, reader->error_size, "line %d: %s", reader->line, message);
}

static Json *new_value(JsonKind kind) {
    Json *value = calloc(1, sizeof(Json));
    if (value != NULL) value->kind = kind;
    return value;
}

static void skip_space(Reader *reader) {
    while (*reader->p == ' ' || *reader->p == '\t' || *reader->p == '\r' || *reader->p == '\n') {
        if (*reader->p == '\n') reader->line++;
        reader->p++;
    }
}

static int add_item(Json *container, char *key, Json *item) {
    if (container->count == container->capacity) {
        int capacity = container->capacity == 0 ? 8 : container->capacity * 2;
        Json **items = realloc(container->items, sizeof(Json *) * (size_t)capacity);
        if (items == NULL) return 0;
        container->items = items;
        if (container->kind == JSON_OBJECT) {
            char **keys = realloc(container->keys, sizeof(char *) * (size_t)capacity);
            if (keys == NULL) return 0;
            container->keys = keys;
        }
        container->capacity = capacity;
    }
    if (container->kind == JSON_OBJECT) container->keys[container->count] = key;
    container->items[container->count++] = item;
    return 1;
}

static void put_utf8(char **out, unsigned code) {
    char *o = *out;
    if (code < 0x80) {
        *o++ = (char)code;
    } else if (code < 0x800) {
        *o++ = (char)(0xC0 | (code >> 6));
        *o++ = (char)(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        *o++ = (char)(0xE0 | (code >> 12));
        *o++ = (char)(0x80 | ((code >> 6) & 0x3F));
        *o++ = (char)(0x80 | (code & 0x3F));
    } else {
        *o++ = (char)(0xF0 | (code >> 18));
        *o++ = (char)(0x80 | ((code >> 12) & 0x3F));
        *o++ = (char)(0x80 | ((code >> 6) & 0x3F));
        *o++ = (char)(0x80 | (code & 0x3F));
    }
    *out = o;
}

static int read_hex(const char *p, unsigned *code) {
    *code = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        unsigned digit;
        if (c >= '0' && c <= '9') digit = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') digit = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = (unsigned)(c - 'A' + 10);
        else return 0;
        *code = *code * 16 + digit;
    }
    return 1;
}

static char *read_string(Reader *reader) {
    const char *start = ++reader->p;
    size_t length = 0;
    while (*reader->p != '"') {
        if (*reader->p == '\0' || *reader->p == '\n') {
            fail(reader, "text without a closing quote");
            return NULL;
        }
        if (*reader->p == '\\' && reader->p[1] != '\0') reader->p++;
        reader->p++;
        length++;
    }

    /* Escapes never make the text longer, except \u, which is at most 4 bytes for 6 characters. */
    char *text = malloc((size_t)(reader->p - start) + 1);
    if (text == NULL) {
        fail(reader, "out of memory");
        return NULL;
    }
    char *out = text;
    for (const char *p = start; p < reader->p; p++) {
        if (*p != '\\') {
            *out++ = *p;
            continue;
        }
        p++;
        switch (*p) {
            case '"': *out++ = '"'; break;
            case '\\': *out++ = '\\'; break;
            case '/': *out++ = '/'; break;
            case 'b': *out++ = '\b'; break;
            case 'f': *out++ = '\f'; break;
            case 'n': *out++ = '\n'; break;
            case 'r': *out++ = '\r'; break;
            case 't': *out++ = '\t'; break;
            case 'u': {
                unsigned code;
                if (p + 4 >= reader->p || !read_hex(p + 1, &code)) {
                    fail(reader, "bad \\u escape");
                    free(text);
                    return NULL;
                }
                p += 4;
                if (code >= 0xD800 && code <= 0xDBFF && p + 6 < reader->p && p[1] == '\\' && p[2] == 'u') {
                    unsigned low;
                    if (read_hex(p + 3, &low) && low >= 0xDC00 && low <= 0xDFFF) {
                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        p += 6;
                    }
                }
                put_utf8(&out, code);
                break;
            }
            default:
                fail(reader, "unknown escape in text");
                free(text);
                return NULL;
        }
    }
    *out = '\0';
    (void)length;
    reader->p++;
    return text;
}

static Json *read_value(Reader *reader);

static Json *read_container(Reader *reader, JsonKind kind) {
    char close = kind == JSON_OBJECT ? '}' : ']';
    Json *container = new_value(kind);
    if (container == NULL) {
        fail(reader, "out of memory");
        return NULL;
    }
    if (++reader->depth > 64) {
        fail(reader, "too deeply nested");
        return container;
    }
    reader->p++;
    skip_space(reader);
    if (*reader->p == close) {
        reader->p++;
        reader->depth--;
        return container;
    }

    for (;;) {
        char *key = NULL;
        if (kind == JSON_OBJECT) {
            skip_space(reader);
            if (*reader->p != '"') {
                fail(reader, "expected a key in quotes");
                return container;
            }
            key = read_string(reader);
            if (key == NULL) return container;
            skip_space(reader);
            if (*reader->p != ':') {
                free(key);
                fail(reader, "expected ':' after the key");
                return container;
            }
            reader->p++;
        }
        Json *item = read_value(reader);
        if (item == NULL || !add_item(container, key, item)) {
            free(key);
            json_free(item);
            fail(reader, "expected a value");
            return container;
        }
        if (reader->failed) return container;

        skip_space(reader);
        if (*reader->p == ',') {
            reader->p++;
            skip_space(reader);
            if (*reader->p == close) {
                fail(reader, "extra ',' before the end");
                return container;
            }
            continue;
        }
        if (*reader->p == close) {
            reader->p++;
            reader->depth--;
            return container;
        }
        fail(reader, kind == JSON_OBJECT ? "expected ',' or '}'" : "expected ',' or ']'");
        return container;
    }
}

static Json *read_value(Reader *reader) {
    skip_space(reader);
    char c = *reader->p;
    if (c == '{') return read_container(reader, JSON_OBJECT);
    if (c == '[') return read_container(reader, JSON_ARRAY);
    if (c == '"') {
        char *text = read_string(reader);
        if (text == NULL) return NULL;
        Json *value = new_value(JSON_STRING);
        if (value == NULL) {
            free(text);
            return NULL;
        }
        value->text = text;
        return value;
    }
    if (strncmp(reader->p, "true", 4) == 0 || strncmp(reader->p, "false", 5) == 0) {
        Json *value = new_value(JSON_BOOL);
        if (value == NULL) return NULL;
        value->boolean = c == 't';
        reader->p += value->boolean ? 4 : 5;
        return value;
    }
    if (strncmp(reader->p, "null", 4) == 0) {
        reader->p += 4;
        return new_value(JSON_NULL);
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        const char *start = reader->p;
        reader->p++;
        while ((*reader->p >= '0' && *reader->p <= '9') || *reader->p == '.' || *reader->p == 'e' ||
               *reader->p == 'E' || *reader->p == '+' || *reader->p == '-') {
            reader->p++;
        }
        Json *value = new_value(JSON_NUMBER);
        if (value == NULL) return NULL;
        size_t length = (size_t)(reader->p - start);
        value->text = malloc(length + 1);
        if (value->text != NULL) {
            memcpy(value->text, start, length);
            value->text[length] = '\0';
        }
        return value;
    }
    fail(reader, "expected a value");
    return NULL;
}

Json *json_parse(const char *text, char *error, size_t error_size) {
    Reader reader = { text, 1, error, error_size, 0, 0 };
    if (text[0] == '\xEF' && text[1] == '\xBB' && text[2] == '\xBF') reader.p += 3; /* BOM from Notepad */
    Json *value = read_value(&reader);
    if (!reader.failed) {
        skip_space(&reader);
        if (*reader.p != '\0') fail(&reader, "extra text after the end");
    }
    if (reader.failed) {
        json_free(value);
        return NULL;
    }
    return value;
}

void json_free(Json *value) {
    if (value == NULL) return;
    for (int i = 0; i < value->count; i++) {
        json_free(value->items[i]);
        if (value->keys != NULL) free(value->keys[i]);
    }
    free(value->items);
    free(value->keys);
    free(value->text);
    free(value);
}

Json *json_get(const Json *object, const char *key) {
    if (object == NULL || object->kind != JSON_OBJECT) return NULL;
    for (int i = 0; i < object->count; i++) {
        if (strcmp(object->keys[i], key) == 0) return object->items[i];
    }
    return NULL;
}

const char *json_string(const Json *object, const char *key) {
    Json *value = json_get(object, key);
    return value != NULL && value->kind == JSON_STRING ? value->text : NULL;
}

Json *json_new_object(void) {
    return new_value(JSON_OBJECT);
}

Json *json_new_string(const char *text) {
    Json *value = new_value(JSON_STRING);
    if (value == NULL) return NULL;
    size_t length = strlen(text);
    value->text = malloc(length + 1);
    if (value->text == NULL) {
        free(value);
        return NULL;
    }
    memcpy(value->text, text, length + 1);
    return value;
}

void json_set(Json *object, const char *key, Json *value) {
    if (object == NULL || object->kind != JSON_OBJECT || value == NULL) {
        json_free(value);
        return;
    }
    for (int i = 0; i < object->count; i++) {
        if (strcmp(object->keys[i], key) == 0) {
            json_free(object->items[i]);
            object->items[i] = value;
            return;
        }
    }
    size_t length = strlen(key);
    char *copy = malloc(length + 1);
    if (copy == NULL) {
        json_free(value);
        return;
    }
    memcpy(copy, key, length + 1);
    if (!add_item(object, copy, value)) {
        free(copy);
        json_free(value);
    }
}

void json_remove(Json *object, const char *key) {
    if (object == NULL || object->kind != JSON_OBJECT) return;
    for (int i = 0; i < object->count; i++) {
        if (strcmp(object->keys[i], key) != 0) continue;
        json_free(object->items[i]);
        free(object->keys[i]);
        for (int j = i + 1; j < object->count; j++) {
            object->items[j - 1] = object->items[j];
            object->keys[j - 1] = object->keys[j];
        }
        object->count--;
        return;
    }
}

static void write_string(FILE *out, const char *text) {
    fputc('"', out);
    for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; p++) {
        switch (*p) {
            case '"': fputs("\\\"", out); break;
            case '\\': fputs("\\\\", out); break;
            case '\n': fputs("\\n", out); break;
            case '\r': fputs("\\r", out); break;
            case '\t': fputs("\\t", out); break;
            default:
                if (*p < 0x20) {
                    fprintf(out, "\\u%04x", *p);
                } else {
                    fputc(*p, out);
                }
        }
    }
    fputc('"', out);
}

static void write_value(FILE *out, const Json *value, int indent) {
    switch (value->kind) {
        case JSON_NULL: fputs("null", out); return;
        case JSON_BOOL: fputs(value->boolean ? "true" : "false", out); return;
        case JSON_NUMBER: fputs(value->text != NULL ? value->text : "0", out); return;
        case JSON_STRING: write_string(out, value->text); return;
        case JSON_ARRAY:
        case JSON_OBJECT: break;
    }

    int object = value->kind == JSON_OBJECT;
    if (value->count == 0) {
        fputs(object ? "{}" : "[]", out);
        return;
    }
    fputs(object ? "{\n" : "[\n", out);
    for (int i = 0; i < value->count; i++) {
        fprintf(out, "%*s", indent + 2, "");
        if (object) {
            write_string(out, value->keys[i]);
            fputs(": ", out);
        }
        write_value(out, value->items[i], indent + 2);
        fputs(i + 1 < value->count ? ",\n" : "\n", out);
    }
    fprintf(out, "%*s%c", indent, "", object ? '}' : ']');
}

int json_write_file(const Json *value, const char *path) {
    FILE *out = fopen(path, "wb");
    if (out == NULL) return 0;
    write_value(out, value, 0);
    fputc('\n', out);
    return fclose(out) == 0;
}
