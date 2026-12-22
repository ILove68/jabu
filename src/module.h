#ifndef JABU_MODULE_H
#define JABU_MODULE_H

#include "arena.h"
#include "ast.h"

/* Reads the file at path and every file it imports, and joins them into one program.
   Names from an imported module get its name in front: dobro in math.jabu becomes math.dobro. */
int load_program(const char *path, Arena *arena, Program *program);

/* Uses text instead of reading the main file from disk (the editor's unsaved text).
   load_program takes it and frees it with the rest. */
void module_main_source(char *text);

/* The text of the main file, once load_program read it. */
const char *module_main_text(void);

/* Frees the source text of the files. Call it once the program is no longer needed. */
void free_modules(void);

#endif
