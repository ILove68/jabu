#ifndef JABU_CODEGEN_H
#define JABU_CODEGEN_H

#include <stdio.h>

#include "ast.h"

int codegen_c(const Program *program, const char *path, FILE *out);

#endif
