#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arena.h"
#include "lexer.h"
#include "parser.h"

static char *read_file(const char *path) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) return NULL;

    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    rewind(file);

    char *source = malloc((size_t)size + 1);
    if (source != NULL) {
        size_t read = fread(source, 1, (size_t)size, file);
        source[read] = '\0';
    }

    fclose(file);
    return source;
}

static void print_tokens(const char *source) {
    Lexer lexer;
    lexer_init(&lexer, source);

    Token token;
    do {
        token = lexer_next(&lexer);
        printf("%3d  %-14s %.*s\n", token.line, token_kind_name(token.kind), token.length, token.start);
    } while (token.kind != TOKEN_EOF);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: jabu tokens <file>\n");
        fprintf(stderr, "       jabu ast <file>\n");
        return 1;
    }

    const char *command = argv[1];
    const char *path = argv[2];

    char *source = read_file(path);
    if (source == NULL) {
        fprintf(stderr, "error: could not read %s\n", path);
        return 1;
    }

    int status = 0;

    if (strcmp(command, "tokens") == 0) {
        print_tokens(source);
    } else if (strcmp(command, "ast") == 0) {
        Arena arena;
        arena_init(&arena);
        Program program;
        if (parse_program(source, path, &arena, &program)) {
            ast_print(&program);
        } else {
            status = 1;
        }
        arena_free(&arena);
    } else {
        fprintf(stderr, "error: unknown command '%s'\n", command);
        status = 1;
    }

    free(source);
    return status;
}
