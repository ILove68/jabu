#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include "arena.h"
#include "codegen.h"
#include "lexer.h"
#include "module.h"
#include "json.h"
#include "package.h"
#include "system.h"
#include "parser.h"

#ifndef JABU_VERSION
#define JABU_VERSION "dev"
#endif

static void print_tokens(const char *source) {
    Lexer lexer;
    lexer_init(&lexer, source);

    Token token;
    do {
        token = lexer_next(&lexer);
        printf("%3d  %-14s %.*s\n", token.line, token_kind_name(token.kind), token.length, token.start);
    } while (token.kind != TOKEN_EOF);
}

static int choose_compiler(char *out, size_t size) {
    const char *chosen = getenv("JABU_CC");
    if (chosen != NULL && chosen[0] != '\0') {
        snprintf(out, size, "%s", chosen);
        return 1;
    }

    if (find_in_path("gcc", out, size)) return 1;
    if (find_in_path("cc", out, size)) return 1;
    if (find_in_path("clang", out, size)) return 1;   /* Termux installs clang */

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
    if (!make_folders("build")) {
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
#elif defined(__APPLE__)
        fprintf(stderr, "error: no C compiler found. Install one with 'xcode-select --install'\n");
#else
        fprintf(stderr, "error: no C compiler found. Install one with 'sudo apt install build-essential'\n");
#endif
        return 0;
    }

#ifdef _WIN32
    char *const cc[] = {
        compiler, "-std=c11", "-O2", "-w", "-o", binary, c_path, NULL
    };
#else
    /* -ldl: std/ws loads OpenSSL with dlopen, which older Linux keeps in libdl */
    char *const cc[] = {
        compiler, "-std=c11", "-O2", "-w", "-o", binary, c_path, "-ldl", NULL
    };
#endif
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

static int parse_version(const char *text, int parts[3]) {
    if (text[0] == 'v') text++;
    return sscanf(text, "%d.%d.%d", &parts[0], &parts[1], &parts[2]) == 3;
}

/* Asks GitHub for the latest release, for at most 3 seconds. Says nothing when offline. */
static void check_new_version(void) {
    int current[3];
    if (!parse_version(JABU_VERSION, current)) return;
    const char *home = home_folder();
    char curl[600];
    if (home == NULL || !find_tool("curl", curl, sizeof(curl))) return;

    char folder[1024];
    char file[1100];
    snprintf(folder, sizeof(folder), "%s" DIR_SEPARATOR ".jabu", home);
    if (!make_folders(folder)) return;
    snprintf(file, sizeof(file), "%s" DIR_SEPARATOR "latest-release.json", folder);

    char *const args[] = { curl, "-fsL", "--max-time", "3", "-H", "User-Agent: jabu", "-o", file,
                           "https://api.github.com/repos/jabulang/jabu/releases/latest", NULL };
    if (run_process(args) != 0) {
        remove(file);
        return;
    }
    char *text = read_file(file);
    remove(file);
    if (text == NULL) return;
    char error[100];
    Json *release = json_parse(text, error, sizeof(error));
    free(text);
    const char *tag = json_string(release, "tag_name");
    int latest[3];
    if (tag != NULL && parse_version(tag, latest)) {
        int newer = latest[0] != current[0] ? latest[0] > current[0]
                  : latest[1] != current[1] ? latest[1] > current[1]
                  : latest[2] > current[2];
        if (newer) {
            printf("\nA new version is out: %d.%d.%d\nUpdate with: jabu update\n", latest[0], latest[1], latest[2]);
        } else {
            printf("You have the latest version\n");
        }
    }
    json_free(release);
}

static void usage(void) {
    fprintf(stderr,
        "usage: jabu <command> [file]\n"
        "\n"
        "commands:\n"
        "  run <file>        build and run the program\n"
        "  build <file>      build the program into build/\n"
        "  check <file>      look for errors without building\n"
        "  init              create jabu.json and main.jabu here\n"
        "  install [name]    install packages (all of jabu.json, or the ones named)\n"
        "  remove <name>     remove a package\n"
        "  update            update Jabu to the latest version\n"
        "  version           show the Jabu version\n"
        "\n"
        "  c, ast, tokens    show the generated C, the syntax tree or the tokens of a file\n");
}


int main(int argc, char **argv) {
#ifdef _WIN32
    SetConsoleOutputCP(65001);
#endif
    if (argc >= 2 && strcmp(argv[1], "install") == 0) return command_install(argc - 2, argv + 2);
    if (argc == 2 && strcmp(argv[1], "init") == 0) return command_init();
    if (argc >= 3 && strcmp(argv[1], "remove") == 0) return command_remove(argc - 2, argv + 2);

    if (argc == 2 && (strcmp(argv[1], "version") == 0 || strcmp(argv[1], "--version") == 0)) {
        printf("jabu %s\n", JABU_VERSION);
        fflush(stdout);
        check_new_version();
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
        strcmp(command, "ast") != 0 && strcmp(command, "tokens") != 0 && strcmp(command, "check") != 0) {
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

    double start = now_seconds();
    Arena arena;
    arena_init(&arena);
    Program program;
    int status = 1;

    if (load_program(path, &arena, &program)) {
        char took[32];
        if (strcmp(command, "check") == 0) {
            status = codegen_c(&program, path, NULL) ? 0 : 1;
            format_time(now_seconds() - start, took, sizeof(took));
            if (status == 0) fprintf(stderr, "No errors in %s (%s)\n", path, took);
        } else if (strcmp(command, "ast") == 0) {
            ast_print(&program);
            status = 0;
        } else if (strcmp(command, "c") == 0) {
            status = codegen_c(&program, path, stdout) ? 0 : 1;
        } else {
            char binary[256];
            if (build(&program, path, binary, sizeof(binary))) {
                status = 0;
                if (strcmp(command, "build") == 0) {
                    format_time(now_seconds() - start, took, sizeof(took));
                    fprintf(stderr, "Built %s in %s\n", binary, took);
                }
                if (strcmp(command, "run") == 0) {
                    arena_free(&arena);
                    free_modules();
                    /* jabu run app.jabu a b: the program gets a and b in env.args() */
                    char *args[32];
                    int count = 0;
                    args[count++] = binary;
                    for (int i = 3; i < argc && count < 31; i++) args[count++] = argv[i];
                    args[count] = NULL;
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
