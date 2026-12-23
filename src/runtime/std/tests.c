/* std/tests: colors, the clock, and the results that "jabu test" reads.
 *
 * jabu test sets JABU_TESTS_REPORT to a file, and the program writes a line there for each thing
 * that happens (src/test.c reads them): "T 3" (3 cases will run), "> name" (a case started),
 * "P" (it passed) and "F" (it failed). Each line is written right away, so jabu test
 * knows which case was running if the program breaks in the middle.
 */
#ifndef JABU_RUNTIME
#include "../editor.h"
#include "../gc.c"
#include "../text.c"
#include "core.c"
#endif

#include <time.h>

#ifdef _WIN32
void *GetStdHandle(unsigned long which);
int GetConsoleMode(void *handle, unsigned long *mode);
int SetConsoleMode(void *handle, unsigned long mode);
unsigned long long GetTickCount64(void);
#else
#include <unistd.h>
#endif

/* True when the output is a terminal, not a file or a pipe. */
static bool jabu_std__tests__colors_raw(void) {
    static int colors = -1;
    if (colors >= 0) return colors != 0;
#ifdef _WIN32
    void *console = GetStdHandle((unsigned long)-11);
    unsigned long mode;
    colors = GetConsoleMode(console, &mode) && SetConsoleMode(console, mode | 1UL | 4UL);
#else
    colors = isatty(1) != 0;
#endif
    return colors != 0;
}

static int64_t jabu_std__tests__clock_raw(void) {
#ifdef _WIN32
    return (int64_t)GetTickCount64();
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
#endif
}

static FILE *jabu_tests_report(void) {
    static FILE *report = NULL;
    static bool opened = false;
    if (!opened) {
        opened = true;
        const char *path = getenv("JABU_TESTS_REPORT");
        if (path != NULL && path[0] != '\0') report = fopen(path, "ab");
    }
    return report;
}

static bool jabu_std__tests__in_runner_raw(void) {
    return jabu_tests_report() != NULL;
}

static void jabu_std__tests__begin_raw(int64_t count) {
    FILE *report = jabu_tests_report();
    if (report == NULL) return;
    fprintf(report, "T %lld\n", (long long)count);
    fflush(report);
}

static void jabu_std__tests__case_raw(const char *description) {
    FILE *report = jabu_tests_report();
    if (report == NULL) return;
    fputs("> ", report);
    for (const char *p = description; *p != '\0'; p++) fputc(*p == '\n' || *p == '\r' ? ' ' : *p, report);
    fputc('\n', report);
    fflush(report);
}

static void jabu_std__tests__result_raw(bool passed) {
    FILE *report = jabu_tests_report();
    if (report == NULL) return;
    fputs(passed ? "P\n" : "F\n", report);
    fflush(report);
}
