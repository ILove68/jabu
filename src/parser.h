#ifndef JABU_PARSER_H
#define JABU_PARSER_H

#include "arena.h"
#include "ast.h"

int parse_program(const char *source, const char *path, Arena *arena, Program *program);

#endif
