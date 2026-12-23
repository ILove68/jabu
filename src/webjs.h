#ifndef JABU_WEBJS_H
#define JABU_WEBJS_H

#include <stddef.h>

#include "ast.h"

/* 1 when the program has a <script server>, so it needs QuickJS. */
int webjs_used(const Program *program);

/* The path of the object with QuickJS, compiled the first time and kept in folder. With keep 0 the object is
   only for this time, and the caller removes it. Returns 0 when it could not be made. */
int webjs_object(const char *compiler, const char *folder, int keep, int id, char *out, size_t size);

#endif
