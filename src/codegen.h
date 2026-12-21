#ifndef JABU_CODEGEN_H
#define JABU_CODEGEN_H

#include <stdio.h>

#include "ast.h"

/* Writes the program as C to out. With out NULL it only looks for errors,
   and the program does not need a main (for libraries). */
int codegen_c(const Program *program, const char *path, FILE *out);

#endif
