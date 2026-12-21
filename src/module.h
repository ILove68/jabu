#ifndef JABU_MODULE_H
#define JABU_MODULE_H

#include "arena.h"
#include "ast.h"

/* Reads the file at path and every file it imports, and joins them into one program.
   Names from an imported module get its name in front: dobro in math.jabu becomes math.dobro. */
int load_program(const char *path, Arena *arena, Program *program);

/* Frees the source text of the files. Call it once the program is no longer needed. */
void free_modules(void);

#endif
