#include <stdio.h>
#include <stdlib.h>

#include "lexer.h"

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

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: jabu <file>\n");
        return 1;
    }

    char *source = read_file(argv[1]);
    if (source == NULL) {
        fprintf(stderr, "error: could not read %s\n", argv[1]);
        return 1;
    }

    Lexer lexer;
    lexer_init(&lexer, source);

    Token token;
    do {
        token = lexer_next(&lexer);
        printf("%d: %d '%.*s'\n", token.line, token.kind, token.length, token.start);
    } while (token.kind != TOKEN_EOF);

    free(source);
    return 0;
}