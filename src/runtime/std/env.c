/* std/env: environment variables and the program's arguments. */
#ifndef JABU_RUNTIME
#include "../editor.h"
#include "../gc.c"
#include "../text.c"
#include "core.c"
#endif


JABU_STD_ERRORS(env)

/* .env files
 *
 * The first env.get() reads the .env files of the folder the program runs in,
 * picked by JABU_ENV ("development" when it isn't set). From the strongest to the weakest:
 *
 *   1. the real environment (the system, the host's panel, "export X=1")
 *   2. .env.<mode>.local
 *   3. .env.local
 *   4. .env.<mode>
 *   5. .env
 *
 * A file never replaces a variable that already exists, so reading them in this order
 * gives the right one. JABU_ENV itself can also be written in .env.
 */

static void jabu_env_set(const char *name, const char *value) {
    if (getenv(name) != NULL) return;
#ifdef _WIN32
    /* Windows has no empty variables: "NAME=" would remove it */
    if (value[0] == '\0') return;
    size_t size = strlen(name) + strlen(value) + 2;
    char *pair = malloc(size);
    if (pair == NULL) return;
    snprintf(pair, size, "%s=%s", name, value);
    _putenv(pair);
    free(pair);
#else
    setenv(name, value, 0);
#endif
}

static int jabu_env_space(char c) {
    return c == ' ' || c == '\t' || c == '\r';
}

/* One line: KEY=value, export KEY=value, KEY="with \n escapes", KEY='as it is', KEY=x # comment.
   With only_name set, just that variable is read (used to find JABU_ENV in .env). */
static void jabu_env_line(char *line, const char *only_name) {
    while (jabu_env_space(*line)) line++;
    if (*line == '#' || *line == '\0') return;
    if (strncmp(line, "export ", 7) == 0) {
        line += 7;
        while (jabu_env_space(*line)) line++;
    }

    char *equals = strchr(line, '=');
    if (equals == NULL) return;
    char *name_end = equals;
    while (name_end > line && jabu_env_space(name_end[-1])) name_end--;
    if (name_end == line) return;
    *name_end = '\0';
    for (char *c = line; *c; c++) {
        if (!(*c == '_' || (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '.')) return;
    }
    if (only_name != NULL && strcmp(line, only_name) != 0) return;

    char *value = equals + 1;
    while (jabu_env_space(*value)) value++;

    if (*value == '"') {
        /* double quotes: \n, \t, \" and \\ work */
        char *out = value;
        char *in = value + 1;
        while (*in && *in != '"') {
            if (*in == '\\' && in[1] != '\0') {
                in++;
                *out++ = *in == 'n' ? '\n' : *in == 't' ? '\t' : *in == 'r' ? '\r' : *in;
                in++;
            } else {
                *out++ = *in++;
            }
        }
        *out = '\0';
    } else if (*value == '\'') {
        /* single quotes: exactly what is written */
        value++;
        char *close = strchr(value, '\'');
        if (close != NULL) *close = '\0';
    } else {
        /* no quotes: a " #" starts a comment, and spaces at the end don't count */
        for (char *c = value; *c; c++) {
            if (*c == '#' && c > value && jabu_env_space(c[-1])) {
                *c = '\0';
                break;
            }
        }
        size_t length = strlen(value);
        while (length > 0 && jabu_env_space(value[length - 1])) value[--length] = '\0';
    }
    jabu_env_set(line, value);
}

/* Reads a whole .env file. Returns 0 when it can't be opened. */
static int jabu_env_file(const char *path, const char *only_name) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) return 0;
    char line[8192];
    while (fgets(line, sizeof(line), file) != NULL) {
        size_t length = strlen(line);
        if (length > 0 && line[length - 1] == '\n') line[length - 1] = '\0';
        jabu_env_line(line, only_name);
    }
    fclose(file);
    return 1;
}

static const char *jabu_env_mode_name(void) {
    const char *mode = getenv("JABU_ENV");
    return mode != NULL && mode[0] != '\0' ? mode : "development";
}

static bool jabu_env_loaded = false;

static void jabu_env_autoload(void) {
    if (jabu_env_loaded) return;
    jabu_env_loaded = true;
    jabu_env_file(".env", "JABU_ENV");   /* the mode can come from .env too */

    const char *mode = jabu_env_mode_name();
    char path[300];
    snprintf(path, sizeof(path), ".env.%.200s.local", mode);
    jabu_env_file(path, NULL);
    jabu_env_file(".env.local", NULL);
    snprintf(path, sizeof(path), ".env.%.200s", mode);
    jabu_env_file(path, NULL);
    jabu_env_file(".env", NULL);
}

static const char *jabu_std__env__mode_raw(void) {
    jabu_env_autoload();
    return jabu_env_mode_name();
}

static void jabu_std__env__load_raw(const char *path) {
    jabu_std_ok();
    if (!jabu_env_file(path, NULL)) jabu_std_fail(jabu_concat("could not open ", path));
}

static const char *jabu_std__env__get_raw(const char *name) {
    jabu_std_ok();
    jabu_env_autoload();
    const char *value = getenv(name);
    if (value == NULL) {
        jabu_std_fail(jabu_concat(name, " is not set"));
        return "";
    }
    return value;
}

static int64_t jabu_std__env__arg_count(void) {
    return jabu_argc > 0 ? jabu_argc - 1 : 0;
}

static const char *jabu_std__env__arg(int64_t index) {
    if (index < 0 || index + 1 >= jabu_argc) return "";
    return jabu_argv[index + 1];
}
