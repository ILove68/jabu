#ifndef JABU_RUNTIME
#include "../editor.h"
#endif
#include <errno.h>

/* Shared by the standard library: the last error of a native call, and the program's arguments. */

static const char *jabu_std_error = "";
static bool jabu_std_failed = false;
static int jabu_argc = 0;
static char **jabu_argv = NULL;

static void jabu_std_fail(const char *message) {
    jabu_std_error = message;
    jabu_std_failed = true;
}

static void jabu_std_ok(void) {
    jabu_std_error = "";
    jabu_std_failed = false;
}

static const char *jabu_std_reason(void) {
    return errno != 0 ? jabu_concat(": ", strerror(errno)) : "";
}

/* Every module has failed() and error_text() for its Jabu side. */
#define JABU_STD_ERRORS(module) \
    static bool jabu_std__##module##__failed(void) { return jabu_std_failed; } \
    static const char *jabu_std__##module##__error_text(void) { return jabu_std_error; }
