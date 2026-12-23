/* The JavaScript of the server, for <script server> (jabu/web). It is compiled together with QuickJS,
   once, into an object kept in ~/.jabu/cache, and joined to the programs that use it (src/webjs.c). */
#include <time.h>

static const char jabu_js_server[] =
JABU_JS(server.js)
;

/* A script that never ends would stop the whole server: 2 seconds and 64 MB are the limit. */
static int jabu_js_too_long(JSContext *js, void *opaque) {
    (void)js;
    return clock() - *(clock_t *)opaque > 2 * CLOCKS_PER_SEC;
}

static JSValue jabu_js_eval_at(JSContext *js, JSValueConst self, int count, JSValueConst *args) {
    (void)self;
    if (count < 3) return JS_ThrowTypeError(js, "evalAt needs 3 values");
    int32_t line = 1;
    size_t size;
    JS_ToInt32(js, &line, args[2]);
    const char *code = JS_ToCStringLen(js, &size, args[0]);
    const char *file = JS_ToCString(js, args[1]);
    JSValue result = JS_EXCEPTION;
    if (code != NULL && file != NULL) {
        JSEvalOptions options = { JS_EVAL_OPTIONS_VERSION, JS_EVAL_TYPE_GLOBAL, file, line };
        result = JS_Eval2(js, code, size, &options);
    }
    JS_FreeCString(js, code);
    JS_FreeCString(js, file);
    return result;
}

static char *jabu_js_copy(const char *text) {
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy != NULL) memcpy(copy, text, size);
    return copy;
}

/* "TypeError: x is not a function (pagina.jabu:12)" */
static char *jabu_js_problem(JSContext *js, const char *file) {
    JSValue error = JS_GetException(js);
    const char *message = JS_ToCString(js, error);
    char where[32] = "";
    if (JS_IsError(error)) {
        JSValue stack_value = JS_GetPropertyStr(js, error, "stack");
        const char *stack = JS_ToCString(js, stack_value);
        const char *at = stack != NULL && file[0] != '\0' ? strstr(stack, file) : NULL;
        if (at != NULL && at[strlen(file)] == ':') snprintf(where, sizeof(where), "%d", atoi(at + strlen(file) + 1));
        JS_FreeCString(js, stack);
        JS_FreeValue(js, stack_value);
    }
    if (message == NULL) message = "";
    size_t size = strlen(message) + strlen(file) + 80;
    char *text = malloc(size);
    if (text != NULL) {
        snprintf(text, size, "%s%s%s: error in the JavaScript: %s", file, where[0] != '\0' ? ":" : "", where,
                 message[0] != '\0' ? message : "it took too long or used too much memory");
    }
    if (message[0] != '\0') JS_FreeCString(js, message);
    JS_FreeValue(js, error);
    return text;
}

/* Gives the HTML ready, or the problem with failed = 1. The caller frees it. NULL without memory. */
char *jabu_js_island(const char *const texts[6], int line, int *failed) {
    *failed = 1;
    JSRuntime *runtime = JS_NewRuntime();
    if (runtime == NULL) return NULL;
    clock_t start = clock();
    JS_SetMemoryLimit(runtime, 64 * 1024 * 1024);
    JS_SetMaxStackSize(runtime, 512 * 1024);
    JS_SetInterruptHandler(runtime, jabu_js_too_long, &start);
    JSContext *js = JS_NewContext(runtime);
    char *result = NULL;
    if (js != NULL) {
        JSValue maker = JS_Eval(js, jabu_js_server, sizeof(jabu_js_server) - 1, "jabu/web", JS_EVAL_TYPE_GLOBAL);
        JSValue eval_at = JS_NewCFunction(js, jabu_js_eval_at, "evalAt", 3);
        JSValue render = JS_Call(js, maker, JS_UNDEFINED, 1, (JSValueConst *)&eval_at);
        JSValue args[7];
        for (int i = 0; i < 6; i++) args[i] = JS_NewString(js, texts[i]);
        args[6] = JS_NewInt32(js, line);
        JSValue html = JS_Call(js, render, JS_UNDEFINED, 7, (JSValueConst *)args);
        const char *text = JS_IsException(html) ? NULL : JS_ToCString(js, html);
        if (text != NULL) {
            result = jabu_js_copy(text);
            *failed = result == NULL;
            JS_FreeCString(js, text);
        } else {
            result = jabu_js_problem(js, texts[5]);
        }
        for (int i = 0; i < 7; i++) JS_FreeValue(js, args[i]);
        JS_FreeValue(js, html);
        JS_FreeValue(js, render);
        JS_FreeValue(js, eval_at);
        JS_FreeValue(js, maker);
        JS_FreeContext(js);
    }
    JS_FreeRuntime(runtime);
    return result;
}
