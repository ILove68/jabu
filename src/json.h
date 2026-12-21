#ifndef JABU_JSON_H
#define JABU_JSON_H

#include <stddef.h>

typedef enum {
    JSON_NULL,
    JSON_BOOL,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT
} JsonKind;

typedef struct Json Json;

struct Json {
    JsonKind kind;
    char *text;     /* a string's value, or a number as written */
    int boolean;
    Json **items;   /* array items, or object values */
    char **keys;    /* object keys */
    int count;
    int capacity;
};

/* Reads JSON text. On a mistake returns NULL and writes what is wrong into error. */
Json *json_parse(const char *text, char *error, size_t error_size);
void json_free(Json *value);

Json *json_get(const Json *object, const char *key);
/* The string at key, or NULL if it is missing or not a string. */
const char *json_string(const Json *object, const char *key);

Json *json_new_object(void);
Json *json_new_string(const char *text);
/* Sets key to value, replacing what was there. The object owns value afterwards. */
void json_set(Json *object, const char *key, Json *value);
void json_remove(Json *object, const char *key);

/* Writes the value with two spaces of indentation. Returns 1 on success. */
int json_write_file(const Json *value, const char *path);

#endif
