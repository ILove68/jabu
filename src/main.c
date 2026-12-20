#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "arena.h"
#include "codegen.h"
#include "lexer.h"
#include "parser.h"

#ifndef JABU_VERSION
#define JABU_VERSION "dev"
#endif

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

static int run_process(char *const args[]) {
    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "error: could not start %s\n", args[0]);
        return -1;
    }
    if (pid == 0) {
        execvp(args[0], args);
        fprintf(stderr, "error: could not run %s\n", args[0]);
        _exit(127);
    }

    int status;
    if (waitpid(pid, &status, 0) < 0) return -1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return -1;
}

static void program_name(const char *path, char *name, size_t size) {
    const char *base = strrchr(path, '/');
    base = base != NULL ? base + 1 : path;

    size_t length = strlen(base);
    const char *dot = strrchr(base, '.');
    if (dot != NULL && strcmp(dot, ".jabu") == 0) {
        length = (size_t)(dot - base);
    }
    if (length >= size) length = size - 1;
    memcpy(name, base, length);
    name[length] = '\0';
}

static int build(const Program *program, const char *path, char *binary, size_t size) {
    if (mkdir("build", 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, "error: could not create the build folder\n");
        return 0;
    }

    char name[200];
    program_name(path, name, sizeof(name));

    char c_path[256];
    snprintf(c_path, sizeof(c_path), "build/%s.c", name);
    snprintf(binary, size, "build/%s", name);

    FILE *out = fopen(c_path, "w");
    if (out == NULL) {
        fprintf(stderr, "error: could not write %s\n", c_path);
        return 0;
    }
    int ok = codegen_c(program, path, out);
    fclose(out);
    if (!ok) return 0;

    char *const cc[] = {
        "cc", "-std=c11", "-O2", "-w", "-o", binary, c_path, NULL
    };
    if (run_process(cc) != 0) {
        fprintf(stderr, "error: the C compiler failed\n");
        return 0;
    }
    return 1;
}

static void usage(void) {
    fprintf(stderr,
        "usage: jabu <command> <file>\n"
        "\n"
        "commands:\n"
        "  run     build and run the program\n"
        "  build   build the program into build/\n"
        "  c       show the generated C code\n"
        "  ast     show the syntax tree\n"
        "  tokens  show the tokens\n"
        "  version show the Jabu version\n");
}

int main(int argc, char **argv) {
    if (argc == 2 && (strcmp(argv[1], "version") == 0 || strcmp(argv[1], "--version") == 0)) {
        printf("jabu %s\n", JABU_VERSION);
        return 0;
    }

    if (argc < 3) {
        usage();
        return 1;
    }

    const char *command = argv[1];
    const char *path = argv[2];

    if (strcmp(command, "run") != 0 && strcmp(command, "build") != 0 && strcmp(command, "c") != 0 &&
        strcmp(command, "ast") != 0 && strcmp(command, "tokens") != 0) {
        fprintf(stderr, "error: unknown command '%s'\n\n", command);
        usage();
        return 1;
    }

    char *source = read_file(path);
    if (source == NULL) {
        fprintf(stderr, "error: could not read %s\n", path);
        return 1;
    }

    if (strcmp(command, "tokens") == 0) {
        print_tokens(source);
        free(source);
        return 0;
    }

    Arena arena;
    arena_init(&arena);
    Program program;
    int status = 1;

    if (parse_program(source, path, &arena, &program)) {
        if (strcmp(command, "ast") == 0) {
            ast_print(&program);
            status = 0;
        } else if (strcmp(command, "c") == 0) {
            status = codegen_c(&program, path, stdout) ? 0 : 1;
        } else {
            char binary[256];
            if (build(&program, path, binary, sizeof(binary))) {
                status = 0;
                if (strcmp(command, "run") == 0) {
                    arena_free(&arena);
                    free(source);
                    char *const args[] = { binary, NULL };
                    int code = run_process(args);
                    return code < 0 ? 1 : code;
                }
            }
        }
    }

    arena_free(&arena);
    free(source);
    return status;
}
