#include "webjs.h"

#include <stdio.h>
#include <string.h>

#include "quickjs_embedded.h"
#include "system.h"
#include "webjs_embedded.h"

int webjs_used(const Program *program) {
    static const char name[] = "std.webjs.island_raw";
    for (int i = 0; i < program->fn_count; i++) {
        Token fn = program->fns[i].name;
        if (fn.length == (int)sizeof(name) - 1 && memcmp(fn.start, name, sizeof(name) - 1) == 0) return 1;
    }
    return 0;
}

static unsigned long long hash_text(unsigned long long hash, const char *text) {
    for (; *text != '\0'; text++) hash = (hash ^ (unsigned char)*text) * 1099511628211ULL;
    return hash;
}

int webjs_object(const char *compiler, const char *folder, int keep, int id, char *out, size_t size) {
    /* another version of the engine, or another compiler, is another object */
    unsigned long long hash = hash_text(14695981039346656037ULL, compiler);
    for (int i = 0; quickjs_source[i] != NULL; i++) hash = hash_text(hash, quickjs_source[i]);
    for (int i = 0; js_engine_source[i] != NULL; i++) hash = hash_text(hash, js_engine_source[i]);
    if (keep) {
        snprintf(out, size, "%s" DIR_SEPARATOR "quickjs-%016llx.o", folder, hash);
        if (file_exists(out)) return 1;
    }

    fprintf(stderr, "Preparing the JavaScript of the server (only the first time, it can take a minute)\n");
    char source[1300];
    char object[1300];
    snprintf(source, sizeof(source), "%s" DIR_SEPARATOR "quickjs-%d.c", folder, id);
    snprintf(object, sizeof(object), "%s" DIR_SEPARATOR "quickjs-%d.o", folder, id);
    FILE *file = fopen(source, "wb");
    if (file == NULL) {
        fprintf(stderr, "error: could not write %s\n", source);
        return 0;
    }
    for (int i = 0; quickjs_source[i] != NULL; i++) fputs(quickjs_source[i], file);
    for (int i = 0; js_engine_source[i] != NULL; i++) fputs(js_engine_source[i], file);
    int written = !ferror(file);
    written = fclose(file) == 0 && written;

    char *const cc[] = { (char *)compiler, "-std=gnu11", "-O1", "-w", "-D_GNU_SOURCE", "-c", "-o", object, source, NULL };
    int ok = written && run_process(cc) == 0;
    remove(source);
    if (!ok) {
        remove(object);
        fprintf(stderr, "error: could not compile QuickJS, which <script server> uses (%s)\n", compiler);
        return 0;
    }
    if (!keep) {
        snprintf(out, size, "%s", object);
        return 1;
    }
    /* another jabu may have finished first: then its object is as good as this one */
    if (rename(object, out) != 0) remove(object);
    return file_exists(out);
}
