/* std/env: environment variables and the program's arguments. */
#ifndef JABU_RUNTIME
#include "../editor.h"
#include "../gc.c"
#include "../text.c"
#include "core.c"
#endif


JABU_STD_ERRORS(env)

static const char *jabu_std__env__get_raw(const char *name) {
    jabu_std_ok();
    const char *value = getenv(name);
    if (value == NULL) {
        jabu_std_fail(jabu_concat(name, " is not set"));
        return "";
    }
    return value;
}

static int64_t jabu_std__env__arg_count(void) {
    return jabu_argc > 0 ? jabu_argc - 1 : 0;
}

static const char *jabu_std__env__arg(int64_t index) {
    if (index < 0 || index + 1 >= jabu_argc) return "";
    return jabu_argv[index + 1];
}
