/* Only for editors (VS Code, clangd). The files in src/runtime are pieces that the compiler pastes
 * into every program it builds, after its own includes and helpers. Opened alone, they would not
 * know size_t or jabu_alloc, so each piece includes this file when JABU_RUNTIME is not defined.
 * Generated programs define JABU_RUNTIME, so none of this goes into them. */
#ifndef JABU_EDITOR_H
#define JABU_EDITOR_H

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#endif
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Written by codegen.c in every program. Here they are only stand-ins, so the editor finds them. */
static void jabu_panic(const char *message) { fprintf(stderr, "panic: %s\n", message); exit(1); }
static char *jabu_alloc(size_t size) { return malloc(size); }
static const char *jabu_concat_n(int count, ...) { (void)count; return ""; }
static const char *jabu_concat(const char *a, const char *b) { (void)a; (void)b; return ""; }
static const char *jabu_int_str(int64_t value) { (void)value; return ""; }

/* From gc.c and text.c, for the pieces that use them. */
static void *jabu_gc_alloc(size_t size);
static void *jabu_gc_realloc(void *old, size_t size);
static size_t jabu_utf8_char(const char *s);
static const char *jabu_str_part(const char *s, size_t length);

#endif
