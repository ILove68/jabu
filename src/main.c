#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#ifdef _WIN32
#include <direct.h>
#include <process.h>
#include <windows.h>
#define EXE_SUFFIX ".exe"
#define PATH_SEPARATOR ';'
#define DIR_SEPARATOR "\\"
#else
#include <sys/wait.h>
#include <unistd.h>
#define EXE_SUFFIX ""
#define PATH_SEPARATOR ':'
#define DIR_SEPARATOR "/"
#endif

#include "arena.h"
#include "codegen.h"
#include "lexer.h"
#include "module.h"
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

#ifdef _WIN32
static int run_process(char *const args[]) {
    char *quoted[16];
    char buffers[16][600];
    int count = 0;
    for (; args[count] != NULL && count < 15; count++) {
        if (strchr(args[count], ' ') != NULL) {
            snprintf(buffers[count], sizeof(buffers[count]), "\"%s\"", args[count]);
            quoted[count] = buffers[count];
        } else {
            quoted[count] = args[count];
        }
    }
    quoted[count] = NULL;

    intptr_t status = _spawnvp(_P_WAIT, args[0], (const char *const *)quoted);
    if (status == -1) {
        fprintf(stderr, "error: could not run %s\n", args[0]);
        return -1;
    }
    return (int)status;
}
#else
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
#endif

static int make_folder(const char *path) {
#ifdef _WIN32
    return _mkdir(path);
#else
    return mkdir(path, 0755);
#endif
}

static int file_exists(const char *path) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) return 0;
    fclose(file);
    return 1;
}

static int find_in_path(const char *name, char *out, size_t size) {
    const char *path = getenv("PATH");
    if (path == NULL) return 0;

    while (*path != '\0') {
        const char *end = strchr(path, PATH_SEPARATOR);
        size_t length = end != NULL ? (size_t)(end - path) : strlen(path);
        if (length > 0 && length < 400) {
            snprintf(out, size, "%.*s" DIR_SEPARATOR "%s" EXE_SUFFIX, (int)length, path, name);
            if (file_exists(out)) return 1;
        }
        if (end == NULL) break;
        path = end + 1;
    }
    return 0;
}

static int own_folder(char *out, size_t size) {
#ifdef _WIN32
    DWORD length = GetModuleFileNameA(NULL, out, (DWORD)size);
    if (length == 0 || length >= size) return 0;
#else
    ssize_t length = readlink("/proc/self/exe", out, size - 1);
    if (length <= 0) return 0;
    out[length] = '\0';
#endif
    char *last = NULL;
    for (char *p = out; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') last = p;
    }
    if (last == NULL) return 0;
    *last = '\0';
    return 1;
}

static int choose_compiler(char *out, size_t size) {
    const char *chosen = getenv("JABU_CC");
    if (chosen != NULL && chosen[0] != '\0') {
        snprintf(out, size, "%s", chosen);
        return 1;
    }

    if (find_in_path("gcc", out, size)) return 1;
    if (find_in_path("cc", out, size)) return 1;

    char folder[512];
    if (own_folder(folder, sizeof(folder))) {
        snprintf(out, size, "%s" DIR_SEPARATOR "tcc" DIR_SEPARATOR "tcc" EXE_SUFFIX, folder);
        if (file_exists(out)) return 1;
    }
    if (find_in_path("tcc", out, size)) return 1;
    return 0;
}

static void program_name(const char *path, char *name, size_t size) {
    const char *base = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }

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
    if (make_folder("build") != 0 && errno != EEXIST) {
        fprintf(stderr, "error: could not create the build folder\n");
        return 0;
    }

    char name[200];
    program_name(path, name, sizeof(name));

    char c_path[256];
    snprintf(c_path, sizeof(c_path), "build/%s.c", name);
#ifdef _WIN32
    snprintf(binary, size, "build\\%s" EXE_SUFFIX, name);
#else
    snprintf(binary, size, "build/%s" EXE_SUFFIX, name);
#endif

    FILE *out = fopen(c_path, "w");
    if (out == NULL) {
        fprintf(stderr, "error: could not write %s\n", c_path);
        return 0;
    }
    int ok = codegen_c(program, path, out);
    fclose(out);
    if (!ok) return 0;

    char compiler[1024];
    if (!choose_compiler(compiler, sizeof(compiler))) {
#ifdef _WIN32
        fprintf(stderr, "error: no C compiler found. Keep the 'tcc' folder next to jabu.exe, or install gcc\n");
#else
        fprintf(stderr, "error: no C compiler found. Install one with 'sudo apt install build-essential'\n");
#endif
        return 0;
    }

    char *const cc[] = {
        compiler, "-std=c11", "-O2", "-w", "-o", binary, c_path, NULL
    };
    if (run_process(cc) != 0) {
        fprintf(stderr, "error: the C compiler failed (%s)\n", compiler);
        return 0;
    }
    return 1;
}

#define INSTALL_SH "https://jabu.vinipires.dev/install.sh"
#define INSTALL_PS1 "https://jabu.vinipires.dev/install.ps1"

static void print_install_command(void) {
#ifdef _WIN32
    fprintf(stderr, "  irm " INSTALL_PS1 " | iex\n");
#else
    fprintf(stderr, "  curl -fsSL " INSTALL_SH " | sh\n");
#endif
}

static char *last_separator(char *path) {
    char *last = NULL;
    for (char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') last = p;
    }
    return last;
}

static int set_variable(const char *name, const char *value) {
#ifdef _WIN32
    return _putenv_s(name, value) == 0;
#else
    return setenv(name, value, 1) == 0;
#endif
}

/* Updates Jabu by running the installer again over the folder it was installed in. */
static int update(void) {
    char folder[512];
    if (!own_folder(folder, sizeof(folder))) {
        fprintf(stderr, "error: could not find where Jabu is installed\n");
        return 1;
    }

    /* The installer puts jabu in <install>/bin, and <install> is ~/.jabu unless JABU_INSTALL says otherwise. */
    char *bin = last_separator(folder);
    int installed = bin != NULL && strcmp(bin + 1, "bin") == 0;
    if (installed) {
        *bin = '\0';
        char *name = last_separator(folder);
        installed = getenv("JABU_INSTALL") != NULL || (name != NULL && strcmp(name + 1, ".jabu") == 0);
    }
    if (!installed) {
        fprintf(stderr, "error: this Jabu was not installed with the installer, so it can't update itself\n\n");
        fprintf(stderr, "Install it with:\n");
        print_install_command();
        return 1;
    }

    if (!set_variable("JABU_INSTALL", folder) || !set_variable("JABU_CURRENT", JABU_VERSION)) {
        fprintf(stderr, "error: could not prepare the update\n");
        return 1;
    }

#ifdef _WIN32
    char *const args[] = { "powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command",
                           "irm " INSTALL_PS1 " | iex", NULL };
#else
    char *const args[] = { "sh", "-c",
                           "command -v curl >/dev/null 2>&1 || { echo 'error: curl is needed to update Jabu' >&2; exit 1; }; "
                           "script=$(curl -fsSL " INSTALL_SH ") || { echo 'error: could not download the installer' >&2; exit 1; }; "
                           "printf '%s\\n' \"$script\" | sh",
                           NULL };
#endif
    int status = run_process(args);
    if (status != 0) {
        fprintf(stderr, "error: the update failed\n");
        return 1;
    }
    return 0;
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
        "  version show the Jabu version\n"
        "  update  update Jabu to the latest version\n");
}

int main(int argc, char **argv) {
    if (argc == 2 && (strcmp(argv[1], "version") == 0 || strcmp(argv[1], "--version") == 0)) {
        printf("jabu %s\n", JABU_VERSION);
        return 0;
    }

    if (argc == 2 && strcmp(argv[1], "update") == 0) {
        return update();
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

    if (strcmp(command, "tokens") == 0) {
        char *source = read_file(path);
        if (source == NULL) {
            fprintf(stderr, "error: could not read %s\n", path);
            return 1;
        }
        print_tokens(source);
        free(source);
        return 0;
    }

    Arena arena;
    arena_init(&arena);
    Program program;
    int status = 1;

    if (load_program(path, &arena, &program)) {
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
                    free_modules();
                    char *const args[] = { binary, NULL };
                    int code = run_process(args);
                    return code < 0 ? 1 : code;
                }
            }
        }
    }

    arena_free(&arena);
    free_modules();
    return status;
}
