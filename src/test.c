#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <process.h>
#define test_pid() _getpid()
#else
#include <unistd.h>
#define test_pid() getpid()
#endif

#include "system.h"

typedef struct {
    char **items;
    int count;
    int capacity;
} Names;

static void add_name(Names *names, const char *text) {
    if (names->count == names->capacity) {
        int capacity = names->capacity == 0 ? 32 : names->capacity * 2;
        char **items = realloc(names->items, (size_t)capacity * sizeof(char *));
        if (items == NULL) {
            fprintf(stderr, "error: out of memory\n");
            exit(1);
        }
        names->items = items;
        names->capacity = capacity;
    }
    char *copy = malloc(strlen(text) + 1);
    if (copy == NULL) {
        fprintf(stderr, "error: out of memory\n");
        exit(1);
    }
    strcpy(copy, text);
    names->items[names->count++] = copy;
}

static void free_names(Names *names) {
    for (int i = 0; i < names->count; i++) free(names->items[i]);
    free(names->items);
}

static int compare_names(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* soma.test.jabu */
static int is_test_name(const char *name) {
    static const char end[] = ".test.jabu";
    size_t size = strlen(name), end_size = sizeof(end) - 1;
    return size > end_size && strcmp(name + size - end_size, end) == 0;
}

typedef struct {
    const char *folder;
    Names *files;
} Search;

static void find_tests(const char *folder, Names *files);

static void visit(const char *name, void *data) {
    Search *search = data;
    if (name[0] == '.') return;
    char path[1100];
    int length;
    if (strcmp(search->folder, ".") == 0) {
        length = snprintf(path, sizeof(path), "%s", name);
    } else {
        size_t end = strlen(search->folder);
        int slash = end > 0 && (search->folder[end - 1] == '/' || search->folder[end - 1] == '\\');
        length = snprintf(path, sizeof(path), "%s%s%s", search->folder, slash ? "" : DIR_SEPARATOR, name);
    }
    if (length < 0 || (size_t)length >= sizeof(path)) return;

    if (folder_exists(path)) {
        /* what jabu and others create, and links, which could go around in circles */
        if (strcmp(name, "jabu_modules") == 0 || strcmp(name, "node_modules") == 0 || strcmp(name, "build") == 0) return;
        if (is_link(path)) return;
        find_tests(path, search->files);
        return;
    }
    if (is_test_name(name)) add_name(search->files, path);
}

static void find_tests(const char *folder, Names *files) {
    Search search = { folder, files };
    list_folder(folder, visit, &search);
}

static int use_colors(void) {
#ifdef _WIN32
    HANDLE console = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode;
    return GetConsoleMode(console, &mode) && SetConsoleMode(console, mode | 1 | 4);
#else
    return isatty(1);
#endif
}

static int colors = 0;

static const char *color(const char *code) {
    return colors ? code : "";
}

#define RED color("\033[31m")
#define GREEN color("\033[32m")
#define BOLD color("\033[1m")
#define DIM color("\033[2m")
#define PLAIN color("\033[0m")

typedef struct {
    int files_passed, files_failed;
    int passed, failed, not_run;
    Names failures;   /* "file: case", shown again at the end */
} Results;

static void add_failure(Results *results, const char *file, const char *what) {
    char text[2300];
    snprintf(text, sizeof(text), "%s: %s", file, what);
    add_name(&results->failures, text);
}

/* Something wrong with the file itself, not a case that gave false. */
static void file_problem(Results *results, const char *file, const char *what) {
    printf("  %s✗ %s%s\n", RED, what, PLAIN);
    add_failure(results, file, what);
}

/* Reads what the program wrote (see src/runtime/std/tests.c) and adds it to the results.
   Gives 1 when the whole file passed. */
static int read_report(Results *results, const char *file, char *report, int code) {
    int expected = 0, passed = 0, failed = 0, running = 0;
    char *name = NULL;
    for (char *line = report; line != NULL && *line != '\0';) {
        char *next = strchr(line, '\n');
        if (next != NULL) *next++ = '\0';
        if (line[0] == 'T') {
            expected += atoi(line + 1);
        } else if (line[0] == '>' && line[1] == ' ') {
            name = line + 2;
            running = 1;
        } else if (line[0] == 'P') {
            passed++;
            running = 0;
        } else if (line[0] == 'F') {
            failed++;
            running = 0;
            add_failure(results, file, name != NULL ? name : "?");
        }
        line = next;
    }

    char what[1200];
    int problem = 0;
    if (running) {
        snprintf(what, sizeof(what), "%.1000s (the program stopped here, exit code %d)", name, code);
        file_problem(results, file, what);
        failed++;
        problem = 1;
    } else if (code != 0) {
        snprintf(what, sizeof(what), "the program ended with exit code %d", code);
        file_problem(results, file, what);
        problem = 1;
    }
    int not_run = expected - passed - failed;
    if (not_run > 0) {
        results->not_run += not_run;
        problem = 1;
        /* env.exit(0) or something like it in the middle: nothing else said it was wrong */
        if (!running && code == 0) file_problem(results, file, "the program ended before all the tests ran");
    }
    if (expected == 0 && !problem) printf("  %sno tests%s\n", DIM, PLAIN);

    results->passed += passed;
    results->failed += failed;
    return failed == 0 && !problem;
}

static int interrupted(int code) {
#ifdef _WIN32
    return code == (int)0xC000013A;   /* STATUS_CONTROL_C_EXIT */
#else
    return code == 128 + 2 || code == 128 + 15;   /* SIGINT, SIGTERM */
#endif
}

static void print_score(const char *label, int passed, int failed, int not_run) {
    printf("%s%s%s  %s%d passed%s", BOLD, label, PLAIN, GREEN, passed, PLAIN);
    if (failed > 0) printf(", %s%d failed%s", RED, failed, PLAIN);
    if (not_run > 0) printf(", %d not run", not_run);
    printf("\n");
}

int command_test(const char *self, const char *temp, const char *path) {
    Names files = { NULL, 0, 0 };
    if (folder_exists(path)) {
        find_tests(path, &files);
        if (files.count > 1) qsort(files.items, (size_t)files.count, sizeof(char *), compare_names);
    } else if (!file_exists(path)) {
        fprintf(stderr, "error: %s was not found\n", path);
        return 1;
    } else {
        add_name(&files, path);   /* a file given by name can have any name */
    }
    if (files.count == 0) {
        fprintf(stderr, "error: no tests in %s. Test files end in .test.jabu, like soma.test.jabu\n",
                strcmp(path, ".") == 0 ? "this folder" : path);
        free_names(&files);
        return 1;
    }

    char binary[1300], report[1300];
    snprintf(binary, sizeof(binary), "%s" DIR_SEPARATOR "jabu-test-%d" EXE_SUFFIX, temp, (int)test_pid());
    snprintf(report, sizeof(report), "%s" DIR_SEPARATOR "jabu-test-%d.txt", temp, (int)test_pid());
#ifdef _WIN32
    _putenv_s("JABU_TESTS_REPORT", report);
#else
    setenv("JABU_TESTS_REPORT", report, 1);
#endif

    double start = now_seconds();
    colors = use_colors();
    Results results = { 0 };
    int stopped = 0;
    for (int i = 0; i < files.count && !stopped; i++) {
        const char *file = files.items[i];
        printf("%s%s%s\n", BOLD, file, PLAIN);
        fflush(stdout);

        /* Each file compiles in a jabu of its own: the compiler keeps its state in globals. */
        char *const compile[] = { (char *)self, "test", "--compile", (char *)file, binary, NULL };
        int code = run_program(compile);
        if (interrupted(code)) {
            stopped = 1;
        } else if (code != 0) {
            file_problem(&results, file, "did not compile");
            results.files_failed++;
        } else {
            remove(report);
            char *const run[] = { binary, NULL };
            code = run_program(run);
            char *text = read_file(report);
            if (interrupted(code)) {
                stopped = 1;
            } else if (read_report(&results, file, text, code)) {
                results.files_passed++;
            } else {
                results.files_failed++;
            }
            free(text);
        }
        remove(binary);
        remove(report);
        printf("\n");
    }

    int status = results.files_failed > 0 ? 1 : 0;
    if (stopped) {
        printf("Stopped.\n");
        status = 130;
    } else {
        if (results.failures.count > 0) {
            printf("%sFailed:%s\n", BOLD, PLAIN);
            for (int i = 0; i < results.failures.count; i++) {
                printf("  %s✗%s %s\n", RED, PLAIN, results.failures.items[i]);
            }
            printf("\n");
        }
        char took[32];
        format_time(now_seconds() - start, took, sizeof(took));
        print_score("Files", results.files_passed, results.files_failed, 0);
        print_score("Tests", results.passed, results.failed, results.not_run);
        printf("%sTime%s   %s\n", BOLD, PLAIN, took);
    }
    fflush(stdout);
    free_names(&results.failures);
    free_names(&files);
    return status;
}
