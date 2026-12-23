#include "codegen.h"
#include "runtime_embedded.h"
#include <stdlib.h>
#include <string.h>

typedef enum {
    TYPE_ERROR,
    TYPE_VOID,
    TYPE_INT,
    TYPE_BOOL,
    TYPE_STR,
    TYPE_EMPTY_LIST,
    TYPE_EMPTY_MAP,
    TYPE_NONE,
    TYPE_INFER,      /* the return type of "fn dobro(x: int) { return x * 2 }", before the first return */
    TYPE_STRUCT = 100,
    TYPE_LIST = 10000,
    TYPE_FN = 20000,
    TYPE_MAP = 30000,
    TYPE_OPT = 40000,
    TYPE_RES = 50000
} BaseType;

typedef int Type;

typedef struct {
    Token name;
    Type type;
    int is_var;
    int depth;
} Local;

#define MAX_LOCALS 256

typedef struct {
    const Program *program;
    const char *path;
    FILE *out;
    int had_error;
    Local locals[MAX_LOCALS];
    int local_count;
    int depth;
    Type return_type;
    int temp_count;
    int loop_depth;
    const Expr *catch_root;   /* the one "catch e { ... }" allowed: the whole value of the statement */
    const Expr *hoisted[64];  /* "x?" and "catch { }" already computed before the statement */
    int hoisted_id[64];
    int hoisted_count;
    int in_anon;              /* checking a fn(...) { } written inside other code */
} Gen;

static const Program *current_program;
static char type_buffer[8][128];
static int type_buffer_next = 0;

#define MAX_LIST_TYPES 256

static Type list_elems[MAX_LIST_TYPES];
static int list_type_count = 0;

static int is_struct(Type type) {
    return type >= TYPE_STRUCT && type < TYPE_LIST;
}

static int is_list(Type type) {
    return type >= TYPE_LIST && type < TYPE_FN;
}

/* Function types, like fn(int, str): bool. In C they are pointers to functions. */
#define MAX_FN_TYPES 256
#define MAX_FN_PARAMS 16

typedef struct {
    Type params[MAX_FN_PARAMS];
    int param_count;
    Type result;
} FnType;

static FnType fn_types[MAX_FN_TYPES];
static int fn_type_count = 0;

static int is_fn(Type type) {
    return type >= TYPE_FN && type < TYPE_MAP && type - TYPE_FN < fn_type_count;
}

static Type list_of(Type elem);
static char *next_type_buffer(void);

/* Map types, like {str: int}. Keys are int or str. */
#define MAX_MAP_TYPES 256

typedef struct {
    Type key;
    Type value;
} MapType;

static MapType map_types[MAX_MAP_TYPES];
static int map_type_count = 0;

static int is_map(Type type) {
    return type >= TYPE_MAP && type < TYPE_OPT && type - TYPE_MAP < map_type_count;
}

/* Optional types, like int?: a value or none. */
#define MAX_OPT_TYPES 256
static Type opt_inner[MAX_OPT_TYPES];
static int opt_type_count = 0;

static int is_opt(Type type) {
    return type >= TYPE_OPT && type < TYPE_RES && type - TYPE_OPT < opt_type_count;
}

static Type inner_of(Type type) {
    return is_opt(type) ? opt_inner[type - TYPE_OPT] : TYPE_ERROR;
}

static Type find_opt(Type inner) {
    for (int i = 0; i < opt_type_count; i++) {
        if (opt_inner[i] == inner) return TYPE_OPT + i;
    }
    return TYPE_ERROR;
}

static Type opt_of(Type inner) {
    for (int i = 0; i < opt_type_count; i++) {
        if (opt_inner[i] == inner) return TYPE_OPT + i;
    }
    if (opt_type_count == MAX_OPT_TYPES) return TYPE_ERROR;
    opt_inner[opt_type_count] = inner;
    return TYPE_OPT + opt_type_count++;
}

/* Result types, like int ! str: a value, or an error. The value can be nothing: ! str. */
#define MAX_RES_TYPES 256
typedef struct {
    Type value;
    Type error;
} ResType;
static ResType res_types[MAX_RES_TYPES];
static int res_type_count = 0;

static int is_res(Type type) {
    return type >= TYPE_RES && type - TYPE_RES < res_type_count;
}

static Type ok_of(Type type) {
    return is_res(type) ? res_types[type - TYPE_RES].value : TYPE_ERROR;
}

static Type fail_of(Type type) {
    return is_res(type) ? res_types[type - TYPE_RES].error : TYPE_ERROR;
}

static Type find_res(Type value, Type error_type) {
    for (int i = 0; i < res_type_count; i++) {
        if (res_types[i].value == value && res_types[i].error == error_type) return TYPE_RES + i;
    }
    return TYPE_ERROR;
}

static Type res_of(Type value, Type error) {
    for (int i = 0; i < res_type_count; i++) {
        if (res_types[i].value == value && res_types[i].error == error) return TYPE_RES + i;
    }
    if (res_type_count == MAX_RES_TYPES) return TYPE_ERROR;
    res_types[res_type_count].value = value;
    res_types[res_type_count].error = error;
    return TYPE_RES + res_type_count++;
}

static Type key_of(Type type) {
    return is_map(type) ? map_types[type - TYPE_MAP].key : TYPE_ERROR;
}

static Type value_of(Type type) {
    return is_map(type) ? map_types[type - TYPE_MAP].value : TYPE_ERROR;
}

/* Also creates the list types for keys() and values(). */
static Type map_of(Type key, Type value) {
    for (int i = 0; i < map_type_count; i++) {
        if (map_types[i].key == key && map_types[i].value == value) return TYPE_MAP + i;
    }
    if (map_type_count == MAX_MAP_TYPES) return TYPE_ERROR;
    if (list_of(key) == TYPE_ERROR || list_of(value) == TYPE_ERROR) return TYPE_ERROR;
    map_types[map_type_count].key = key;
    map_types[map_type_count].value = value;
    return TYPE_MAP + map_type_count++;
}

static const char *map_name(Type type, const char *prefix) {
    char *buffer = next_type_buffer();
    snprintf(buffer, sizeof(type_buffer[0]), "%sm%d", prefix, type - TYPE_MAP);
    return buffer;
}

static const FnType *fn_of(Type type) {
    return &fn_types[type - TYPE_FN];
}

static Type fn_type_of(const Type *params, int count, Type result) {
    for (int i = 0; i < fn_type_count; i++) {
        const FnType *known = &fn_types[i];
        if (known->param_count != count || known->result != result) continue;
        int same = 1;
        for (int p = 0; p < count; p++) {
            if (known->params[p] != params[p]) same = 0;
        }
        if (same) return TYPE_FN + i;
    }
    if (fn_type_count == MAX_FN_TYPES || count > MAX_FN_PARAMS) return TYPE_ERROR;
    FnType *type = &fn_types[fn_type_count];
    for (int p = 0; p < count; p++) type->params[p] = params[p];
    type->param_count = count;
    type->result = result;
    return TYPE_FN + fn_type_count++;
}

static Type elem_of(Type type) {
    if (!is_list(type) || type - TYPE_LIST >= list_type_count) return TYPE_ERROR;
    return list_elems[type - TYPE_LIST];
}

static Type list_of(Type elem) {
    for (int i = 0; i < list_type_count; i++) {
        if (list_elems[i] == elem) return TYPE_LIST + i;
    }
    if (list_type_count == MAX_LIST_TYPES) return TYPE_ERROR;
    list_elems[list_type_count] = elem;
    return TYPE_LIST + list_type_count++;
}

static Type find_list(Type elem) {
    for (int i = 0; i < list_type_count; i++) {
        if (list_elems[i] == elem) return TYPE_LIST + i;
    }
    return TYPE_ERROR;
}

static char *next_type_buffer(void) {
    char *buffer = type_buffer[type_buffer_next];
    type_buffer_next = (type_buffer_next + 1) % 8;
    return buffer;
}

static const StructDecl *struct_of(Type type) {
    return &current_program->structs[type - TYPE_STRUCT];
}

/* Names from modules have a dot (math.Point). In C the dot becomes "__". */
static void write_c_name(char *buffer, size_t size, const char *prefix, Token name) {
    size_t length = (size_t)snprintf(buffer, size, "%s", prefix);
    for (int i = 0; i < name.length && length + 3 < size; i++) {
        if (name.start[i] == '.') {
            buffer[length++] = '_';
            buffer[length++] = '_';
        } else {
            buffer[length++] = name.start[i];
        }
    }
    buffer[length] = '\0';
}

/* With an empty prefix this is the name shown to people, otherwise a C name. */
static const char *struct_text(Type type, const char *prefix) {
    const StructDecl *decl = struct_of(type);
    char *buffer = next_type_buffer();
    if (prefix[0] == '\0') {
        snprintf(buffer, sizeof(type_buffer[0]), "%.*s", decl->name.length, decl->name.start);
    } else {
        write_c_name(buffer, sizeof(type_buffer[0]), prefix, decl->name);
    }
    return buffer;
}

static char c_name_buffer[2][256];

static const char *c_name(Token token, int slot) {
    write_c_name(c_name_buffer[slot], sizeof(c_name_buffer[slot]), "", token);
    return c_name_buffer[slot];
}

static const char *type_name(Type type);

static const char *fn_type_name(Type type) {
    const FnType *fn = fn_of(type);
    char text[256];
    size_t length = (size_t)snprintf(text, sizeof(text), "fn(");
    for (int i = 0; i < fn->param_count && length < sizeof(text); i++) {
        length += (size_t)snprintf(text + length, sizeof(text) - length, "%s%s", i > 0 ? ", " : "", type_name(fn->params[i]));
    }
    if (length < sizeof(text)) length += (size_t)snprintf(text + length, sizeof(text) - length, ")");
    if (fn->result != TYPE_VOID && length < sizeof(text)) {
        snprintf(text + length, sizeof(text) - length, ": %s", type_name(fn->result));
    }
    char *buffer = next_type_buffer();
    snprintf(buffer, sizeof(type_buffer[0]), "%.120s", text);
    return buffer;
}

static const char *type_name(Type type) {
    if (is_opt(type)) {
        const char *inner = type_name(inner_of(type));
        char *buffer = next_type_buffer();
        snprintf(buffer, sizeof(type_buffer[0]), "%.120s?", inner);
        return buffer;
    }
    if (is_res(type)) {
        const char *value = ok_of(type) == TYPE_VOID ? "" : type_name(ok_of(type));
        const char *error = type_name(fail_of(type));
        char *buffer = next_type_buffer();
        snprintf(buffer, sizeof(type_buffer[0]), "%.60s%s! %.60s", value, value[0] != '\0' ? " " : "", error);
        return buffer;
    }
    if (type == TYPE_NONE) return "none";
    if (is_fn(type)) return fn_type_name(type);
    if (is_map(type)) {
        const char *key = type_name(key_of(type));
        const char *value = type_name(value_of(type));
        char *buffer = next_type_buffer();
        snprintf(buffer, sizeof(type_buffer[0]), "{%.50s: %.60s}", key, value);
        return buffer;
    }
    if (type == TYPE_EMPTY_MAP) return "empty map";
    if (is_struct(type)) return struct_text(type, "");
    if (is_list(type)) {
        const char *inner = type_name(elem_of(type));
        char *buffer = next_type_buffer();
        snprintf(buffer, sizeof(type_buffer[0]), "[%s]", inner);
        return buffer;
    }
    if (type == TYPE_EMPTY_LIST) return "empty list";
    switch (type) {
        case TYPE_VOID: return "nothing";
        case TYPE_INT: return "int";
        case TYPE_BOOL: return "bool";
        case TYPE_STR: return "str";
        case TYPE_ERROR: break;
    }
    return "?";
}

static const char *list_name(Type type, const char *prefix) {
    char *buffer = next_type_buffer();
    snprintf(buffer, sizeof(type_buffer[0]), "%sl%d", prefix, type - TYPE_LIST);
    return buffer;
}

static const char *c_type(Type type) {
    if (is_opt(type) || is_res(type)) {
        char *buffer = next_type_buffer();
        snprintf(buffer, sizeof(type_buffer[0]), is_opt(type) ? "opt%d" : "res%d", is_opt(type) ? type - TYPE_OPT : type - TYPE_RES);
        return buffer;
    }
    if (is_map(type)) return map_name(type, "");
    if (is_fn(type)) {
        char *buffer = next_type_buffer();
        snprintf(buffer, sizeof(type_buffer[0]), "fn%d", type - TYPE_FN);
        return buffer;
    }
    if (is_struct(type)) return struct_text(type, "s_");
    if (is_list(type)) return list_name(type, "");
    switch (type) {
        case TYPE_INT: return "int64_t";
        case TYPE_BOOL: return "bool";
        case TYPE_STR: return "const char *";
        default: return "void";
    }
}

#define MAX_REPORTED 64

static char reported[MAX_REPORTED][256];
static int reported_count = 0;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
static void error(Gen *gen, int line, const char *format, const char *a, const char *b) {
    gen->had_error = 1;

    char message[256];
    int prefix = snprintf(message, sizeof(message), "%s:%d: error: ", gen->path, line);
    snprintf(message + prefix, sizeof(message) - (size_t)prefix, format, a, b);

    for (int i = 0; i < reported_count; i++) {
        if (strcmp(reported[i], message) == 0) return;
    }
    if (reported_count < MAX_REPORTED) {
        strcpy(reported[reported_count++], message);
    }
    fprintf(stderr, "%s\n", message);
}
#pragma GCC diagnostic pop

static int token_is(Token token, const char *text) {
    return (int)strlen(text) == token.length && memcmp(token.start, text, (size_t)token.length) == 0;
}

static int same_name(Token a, Token b) {
    return a.length == b.length && memcmp(a.start, b.start, (size_t)a.length) == 0;
}

/* "Did you mean ...?": finds the known name closest to a misspelled one.
   It counts the letters that must change, be added, be removed or swap places,
   so "lenght" is 1 away from "length". Names too far away suggest nothing. */
typedef struct {
    char best[96];
    int distance;
} Hint;

static int edit_distance(const char *a, int la, const char *b, int lb) {
    if (la > 63 || lb > 63) return 99;
    int d[64][64];
    for (int i = 0; i <= la; i++) d[i][0] = i;
    for (int j = 0; j <= lb; j++) d[0][j] = j;
    for (int i = 1; i <= la; i++) {
        for (int j = 1; j <= lb; j++) {
            int cost = a[i - 1] == b[j - 1] ? 0 : 1;
            int best = d[i - 1][j] + 1;
            if (d[i][j - 1] + 1 < best) best = d[i][j - 1] + 1;
            if (d[i - 1][j - 1] + cost < best) best = d[i - 1][j - 1] + cost;
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1] && d[i - 2][j - 2] + 1 < best) {
                best = d[i - 2][j - 2] + 1;
            }
            d[i][j] = best;
        }
    }
    return d[la][lb];
}

static void hint_start(Hint *hint) {
    hint->best[0] = '\0';
    hint->distance = 99;
}

static void hint_add(Hint *hint, const char *wrong, int wrong_length, const char *name, int length) {
    /* a one-letter name is close to every other letter, so it gets no hint */
    if (wrong_length < 2 || length <= 0 || length >= (int)sizeof(hint->best) || name[0] == '_') return;
    int distance = edit_distance(wrong, wrong_length, name, length);
    int allowed = wrong_length <= 3 ? 1 : wrong_length <= 6 ? 2 : 3;
    if (distance == 0 || distance > allowed || distance >= hint->distance) return;
    hint->distance = distance;
    memcpy(hint->best, name, (size_t)length);
    hint->best[length] = '\0';
}

static void hint_add_list(Hint *hint, Token wrong, const char **names, int count) {
    for (int i = 0; i < count; i++) hint_add(hint, wrong.start, wrong.length, names[i], (int)strlen(names[i]));
}

static char hint_buffer[128];

/* ". Did you mean 'length'?" or "" when nothing is close */
static const char *hint_text(const Hint *hint) {
    if (hint->best[0] == '\0') return "";
    snprintf(hint_buffer, sizeof(hint_buffer), ". Did you mean '%s'?", hint->best);
    return hint_buffer;
}

static char name_buffer[2][256];

static const char *text(Token token, int slot) {
    int length = token.length < 255 ? token.length : 255;
    memcpy(name_buffer[slot], token.start, (size_t)length);
    name_buffer[slot][length] = '\0';
    return name_buffer[slot];
}

static Token trimmed(const char *start, const char *end, int line) {
    while (start < end && (*start == ' ' || *start == '\t')) start++;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
    Token token = { TOKEN_IDENT, start, (int)(end - start), line };
    return token;
}

static Type type_from_token(Gen *gen, Token token);

/* "req: http.Request" in a function type: the name only explains, so it is left out. */
static Token without_param_name(Token piece) {
    const char *p = piece.start;
    const char *end = piece.start + piece.length;
    while (p < end && ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
                       *p == '_' || (unsigned char)*p >= 0x80)) {
        p++;
    }
    if (p == piece.start) return piece;
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    if (p >= end || *p != ':') return piece;
    return trimmed(p + 1, end, piece.line);
}

/* fn(int, [str]): bool */
static Type fn_type_from_token(Gen *gen, Token token) {
    const char *p = token.start + 2;
    const char *end = token.start + token.length;
    while (p < end && *p == ' ') p++;
    if (p >= end || *p != '(') {
        error(gen, token.line, "unknown type '%s'%s", text(token, 0), "");
        return TYPE_ERROR;
    }
    p++;

    Type params[MAX_FN_PARAMS];
    int count = 0;
    int depth = 0;
    int ok = 1;
    const char *piece = p;
    for (; p < end; p++) {
        if (*p == '(' || *p == '[' || *p == '{') {
            depth++;
        } else if (*p == ')' || *p == ']' || *p == '}') {
            if (depth == 0) break;
            depth--;
        } else if (*p == ',' && depth == 0) {
            if (count == MAX_FN_PARAMS) break;
            params[count] = type_from_token(gen, without_param_name(trimmed(piece, p, token.line)));
            if (params[count++] == TYPE_ERROR) ok = 0;
            piece = p + 1;
        }
    }
    Token last = without_param_name(trimmed(piece, p, token.line));
    if (last.length > 0 && count < MAX_FN_PARAMS) {
        params[count] = type_from_token(gen, last);
        if (params[count++] == TYPE_ERROR) ok = 0;
    }
    if (p >= end) {
        error(gen, token.line, "unknown type '%s'%s", text(token, 0), "");
        return TYPE_ERROR;
    }

    Type result = TYPE_VOID;
    const char *after = p + 1;
    while (after < end && *after == ' ') after++;
    if (after < end && *after == ':') {
        result = type_from_token(gen, trimmed(after + 1, end, token.line));
        if (result == TYPE_ERROR) ok = 0;
    }
    if (!ok) return TYPE_ERROR;
    Type type = fn_type_of(params, count, result);
    if (type == TYPE_ERROR) error(gen, token.line, "too many kinds of functions in one program%s%s", "", "");
    return type;
}

static Type type_from_token(Gen *gen, Token token) {
    if (token.length >= 3 && memcmp(token.start, "fn", 2) == 0 && (token.start[2] == '(' || token.start[2] == ' ')) {
        return fn_type_from_token(gen, token);
    }
    {
        /* int ! str, or ! str: the '!' that is not inside another type */
        const char *end = token.start + token.length;
        const char *bang = NULL;
        int depth = 0;
        for (const char *p = token.start; p < end; p++) {
            if (*p == '(' || *p == '[' || *p == '{') depth++;
            else if (*p == ')' || *p == ']' || *p == '}') depth--;
            else if (*p == '!' && depth == 0 && bang == NULL) bang = p;
        }
        if (bang != NULL) {
            Token value_token = trimmed(token.start, bang, token.line);
            Type value = value_token.length == 0 ? TYPE_VOID : type_from_token(gen, value_token);
            Type error_type = type_from_token(gen, trimmed(bang + 1, end, token.line));
            if (value == TYPE_ERROR || error_type == TYPE_ERROR) return TYPE_ERROR;
            if (is_res(value) || is_res(error_type)) {
                error(gen, token.line, "a type can have only one '!': '%s'%s", text(token, 0), "");
                return TYPE_ERROR;
            }
            Type result = res_of(value, error_type);
            if (result == TYPE_ERROR) error(gen, token.line, "too many kinds of errors in one program%s%s", "", "");
            return result;
        }
        if (token.length > 1 && end[-1] == '?') {
            Type inner = type_from_token(gen, trimmed(token.start, end - 1, token.line));
            if (inner == TYPE_ERROR) return TYPE_ERROR;
            if (is_opt(inner)) {
                error(gen, token.line, "'%s' has two '?'%s", text(token, 0), "");
                return TYPE_ERROR;
            }
            Type optional = opt_of(inner);
            if (optional == TYPE_ERROR) error(gen, token.line, "too many kinds of optional values in one program%s%s", "", "");
            return optional;
        }
    }
    if (token.length > 0 && token.start[0] == '{') {
        /* {str: int}: the ':' that is not inside another type */
        const char *end = token.start + token.length - 1;
        const char *colon = NULL;
        int depth = 0;
        for (const char *p = token.start + 1; p < end; p++) {
            if (*p == '(' || *p == '[' || *p == '{') depth++;
            else if (*p == ')' || *p == ']' || *p == '}') depth--;
            else if (*p == ':' && depth == 0 && colon == NULL) colon = p;
        }
        if (colon == NULL) {
            error(gen, token.line, "unknown type '%s'%s", text(token, 0), "");
            return TYPE_ERROR;
        }
        Type key = type_from_token(gen, trimmed(token.start + 1, colon, token.line));
        Type value = type_from_token(gen, trimmed(colon + 1, end, token.line));
        if (key == TYPE_ERROR || value == TYPE_ERROR) return TYPE_ERROR;
        if (key != TYPE_INT && key != TYPE_STR) {
            error(gen, token.line, "map keys must be int or str, not %s%s", type_name(key), "");
            return TYPE_ERROR;
        }
        Type map = map_of(key, value);
        if (map == TYPE_ERROR) error(gen, token.line, "too many kinds of maps in one program%s%s", "", "");
        return map;
    }
    if (token.length > 0 && token.start[0] == '[') {
        const char *start = token.start + 1;
        const char *end = token.start + token.length - 1;
        while (start < end && (*start == ' ' || *start == '\t')) start++;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
        Token inner = { TOKEN_IDENT, start, (int)(end - start), token.line };
        Type elem = type_from_token(gen, inner);
        if (elem == TYPE_ERROR) return TYPE_ERROR;
        Type list = list_of(elem);
        if (list == TYPE_ERROR) {
            error(gen, token.line, "too many kinds of lists in one program%s%s", "", "");
        }
        return list;
    }
    if (token_is(token, "int")) return TYPE_INT;
    if (token_is(token, "bool")) return TYPE_BOOL;
    if (token_is(token, "str")) return TYPE_STR;
    for (int i = 0; i < gen->program->struct_count; i++) {
        if (same_name(gen->program->structs[i].name, token)) return TYPE_STRUCT + i;
    }
    Hint hint;
    hint_start(&hint);
    static const char *basic_types[] = { "int", "bool", "str" };
    /* "Pont" is a struct name written wrong, never int */
    if (!(token.length > 0 && token.start[0] >= 'A' && token.start[0] <= 'Z')) hint_add_list(&hint, token, basic_types, 3);
    for (int i = 0; i < gen->program->struct_count; i++) {
        Token name = gen->program->structs[i].name;
        if (memchr(name.start, '.', (size_t)name.length) == NULL) hint_add(&hint, token.start, token.length, name.start, name.length);
    }
    error(gen, token.line, "unknown type '%s'%s", text(token, 0), hint_text(&hint));
    return TYPE_ERROR;
}

static Local *find_local(Gen *gen, Token name) {
    for (int i = gen->local_count - 1; i >= 0; i--) {
        if (same_name(gen->locals[i].name, name)) return &gen->locals[i];
    }
    return NULL;
}

static const FnDecl *find_fn(Gen *gen, Token name) {
    for (int i = 0; i < gen->program->fn_count; i++) {
        if (same_name(gen->program->fns[i].name, name)) return &gen->program->fns[i];
    }
    return NULL;
}

/* A name or function that doesn't exist, with the closest one that does.
   Functions from a module are stored as "std.json.parse", so "json.prase" is
   compared only with the functions of that same module. */
static void unknown_name(Gen *gen, int line, Token name, int is_call) {
    const char *dot = NULL;
    for (const char *p = name.start; p < name.start + name.length; p++) {
        if (*p == '.') dot = p;
    }
    Hint hint;
    hint_start(&hint);

    if (dot != NULL) {
        int prefix = (int)(dot - name.start) + 1;
        const char *wrong = dot + 1;
        int wrong_length = name.length - prefix;
        for (int i = 0; i < gen->program->fn_count; i++) {
            Token fn = gen->program->fns[i].name;
            if (fn.length > prefix && memcmp(fn.start, name.start, (size_t)prefix) == 0 &&
                memchr(fn.start + prefix, '.', (size_t)(fn.length - prefix)) == NULL) {
                hint_add(&hint, wrong, wrong_length, fn.start + prefix, fn.length - prefix);
            }
        }
        /* the module as the user knows it: "std.json." -> "json" */
        const char *module = name.start;
        for (const char *p = name.start; p < dot; p++) {
            if (*p == '.') module = p + 1;
        }
        char what[200];
        snprintf(what, sizeof(what), "'%.*s' has no function '%.*s'", (int)(dot - module), module, wrong_length, wrong);
        error(gen, line, "%s%s", what, hint_text(&hint));
        return;
    }

    static const char *builtins[] = { "print", "input" };
    hint_add_list(&hint, name, builtins, 2);
    for (int i = 0; i < gen->program->fn_count; i++) {
        Token fn = gen->program->fns[i].name;
        if (memchr(fn.start, '.', (size_t)fn.length) == NULL) hint_add(&hint, name.start, name.length, fn.start, fn.length);
    }
    for (int i = 0; i < gen->local_count; i++) {
        hint_add(&hint, name.start, name.length, gen->locals[i].name.start, gen->locals[i].name.length);
    }
    if (gen->in_anon && hint.best[0] == '\0') {
        /* most likely a variable of the code around the fn(...) { } */
        error(gen, line, "unknown name '%s'%s", text(name, 0),
              ". A fn(...) { } written inside other code can't use the variables around it: pass it as a parameter");
        return;
    }
    error(gen, line, is_call ? "unknown function '%s'%s" : "unknown name '%s'%s", text(name, 0), hint_text(&hint));
}

/* The type of a function used as a value: fn dobro(x: int): int is fn(int): int. */
static Type fn_result(Gen *gen, const FnDecl *fn);

static Type type_of_fn(Gen *gen, const FnDecl *fn) {
    Type params[MAX_FN_PARAMS];
    if (fn->param_count > MAX_FN_PARAMS) {
        error(gen, fn->name.line, "'%s' has too many parameters to be used as a value%s", text(fn->name, 0), "");
        return TYPE_ERROR;
    }
    for (int i = 0; i < fn->param_count; i++) {
        params[i] = type_from_token(gen, fn->params[i].type);
        if (params[i] == TYPE_ERROR) return TYPE_ERROR;
    }
    Type result = fn_result(gen, fn);
    if (result == TYPE_ERROR) return TYPE_ERROR;
    return fn_type_of(params, fn->param_count, result);
}


/* Hover in the editor: what each name of the open file is. See codegen_info in codegen.h. */
typedef struct {
    int line, col, length;
    char text[200];
} Info;

static const char *info_text = NULL;
static FILE *info_out = NULL;
static Info *infos = NULL;
static int info_count = 0;
static int info_capacity = 0;

void codegen_info(const char *text, FILE *out) {
    info_text = text;
    info_out = out;
}

static void info(Token name, const char *what) {
    if (info_out == NULL || info_text == NULL || name.length <= 0) return;
    size_t size = strlen(info_text);
    if (name.start < info_text || name.start >= info_text + size) return;   /* not written in this file */
    const char *line_start = name.start;
    while (line_start > info_text && line_start[-1] != '\n') line_start--;
    int col = (int)(name.start - line_start);
    for (int i = 0; i < info_count; i++) {
        if (infos[i].line == name.line && infos[i].col == col) {
            snprintf(infos[i].text, sizeof(infos[i].text), "%s", what);
            return;
        }
    }
    if (info_count == info_capacity) {
        int capacity = info_capacity == 0 ? 256 : info_capacity * 2;
        Info *bigger = realloc(infos, sizeof(Info) * (size_t)capacity);
        if (bigger == NULL) return;
        infos = bigger;
        info_capacity = capacity;
    }
    Info *item = &infos[info_count++];
    item->line = name.line;
    item->col = col;
    item->length = name.length;
    snprintf(item->text, sizeof(item->text), "%s", what);
}

void codegen_info_flush(void) {
    if (info_out == NULL) return;
    for (int i = 0; i < info_count; i++) {
        fprintf(info_out, "{\"line\":%d,\"col\":%d,\"length\":%d,\"text\":\"", infos[i].line, infos[i].col, infos[i].length);
        for (const char *c = infos[i].text; *c; c++) {
            if (*c == '"' || *c == '\\') fputc('\\', info_out);
            if ((unsigned char)*c >= 0x20) fputc(*c, info_out);
        }
        fputs("\"}\n", info_out);
    }
    free(infos);
    infos = NULL;
    info_count = info_capacity = 0;
}

/* "nome: str" */
static void info_value(Token name, Type type, const char *kind) {
    if (info_out == NULL || type == TYPE_ERROR) return;
    char what[200];
    snprintf(what, sizeof(what), "%s%.*s: %s", kind, name.length, name.start, type_name(type));
    info(name, what);
}

/* "fn dobro(x: int): int" */
static Type fn_result(Gen *gen, const FnDecl *fn);
static Token last_part(Token name);
/* Where a name is written in the file: a module's function is renamed
   (util.dobro becomes "util.dobro" made by the compiler), and keeps its place in name. */
static Token written_at(const Expr *expr) {
    return expr->kind == EXPR_NAME && expr->has_name == 3 ? expr->name : expr->token;
}

static void info_fn(Gen *gen, Token at, const FnDecl *fn) {
    if (info_out == NULL) return;
    char what[200];
    Token short_name = last_part(fn->name);
    int used = snprintf(what, sizeof(what), "fn %.*s(", fn->is_anon ? 0 : short_name.length, short_name.start);
    for (int i = 0; i < fn->param_count && used < (int)sizeof(what); i++) {
        used += snprintf(what + used, sizeof(what) - (size_t)used, "%s%.*s: %.*s", i ? ", " : "",
                         fn->params[i].name.length, fn->params[i].name.start, fn->params[i].type.length, fn->params[i].type.start);
    }
    Type result = fn_result(gen, fn);
    if (used < (int)sizeof(what)) {
        if (result == TYPE_VOID || result == TYPE_ERROR) snprintf(what + used, sizeof(what) - (size_t)used, ")");
        else snprintf(what + used, sizeof(what) - (size_t)used, "): %s", type_name(result));
    }
    info(at, what);
}

static void declare(Gen *gen, Token name, Type type, int is_var) {
    info_value(name, type, is_var ? "var " : "");
    for (int i = gen->local_count - 1; i >= 0 && gen->locals[i].depth == gen->depth; i--) {
        if (same_name(gen->locals[i].name, name)) {
            error(gen, name.line, "'%s' is already defined here%s", text(name, 0), "");
            return;
        }
    }
    if (gen->local_count == MAX_LOCALS) {
        error(gen, name.line, "too many variables in one function%s%s", "", "");
        return;
    }
    Local *local = &gen->locals[gen->local_count++];
    local->name = name;
    local->type = type;
    local->is_var = is_var;
    local->depth = gen->depth;
}

static void begin_scope(Gen *gen) {
    gen->depth++;
}

static void end_scope(Gen *gen) {
    while (gen->local_count > 0 && gen->locals[gen->local_count - 1].depth == gen->depth) {
        gen->local_count--;
    }
    gen->depth--;
}

/* Forgets the variables of a loop once its body is done. */
static void drop_locals(Gen *gen, int depth) {
    while (gen->local_count > 0 && gen->locals[gen->local_count - 1].depth >= depth) {
        gen->local_count--;
    }
}

static Type check_expr(Gen *gen, const Expr *expr);

static int is_place(const Expr *expr) {
    return expr->kind == EXPR_NAME || expr->kind == EXPR_FIELD || expr->kind == EXPR_INDEX;
}

static int assignable(Type wanted, Type given) {
    if (wanted == TYPE_ERROR || given == TYPE_ERROR) return 1;
    if (given == TYPE_EMPTY_LIST) return is_list(wanted);
    if (given == TYPE_EMPTY_MAP) return is_map(wanted);
    if (is_opt(wanted)) return given == TYPE_NONE || given == wanted || assignable(inner_of(wanted), given);
    if (is_res(wanted) && given != wanted) return ok_of(wanted) != TYPE_VOID && assignable(ok_of(wanted), given);
    return wanted == given;
}

static void expect_type(Gen *gen, int line, Type wanted, Type given) {
    if (!assignable(wanted, given)) {
        error(gen, line, "expected %s but got %s", type_name(wanted), type_name(given));
    }
}

static int needs_copy(Type type) {
    if (is_list(type) || is_map(type)) return 1;
    if (is_opt(type)) return needs_copy(inner_of(type));
    if (is_res(type)) return needs_copy(ok_of(type)) || needs_copy(fail_of(type));
    if (!is_struct(type)) return 0;
    const StructDecl *decl = struct_of(type);
    for (int f = 0; f < decl->field_count; f++) {
        Token field_type = decl->fields[f].type;
        if (field_type.length > 0 && (field_type.start[0] == '[' || field_type.start[0] == '{')) return 1;
        for (int i = 0; i < current_program->struct_count; i++) {
            if (same_name(current_program->structs[i].name, field_type) && needs_copy(TYPE_STRUCT + i)) return 1;
        }
    }
    return 0;
}

static const char *copy_func(Type type) {
    if (is_opt(type) || is_res(type)) {
        char *buffer = next_type_buffer();
        snprintf(buffer, sizeof(type_buffer[0]), "copy_%s", c_type(type));
        return buffer;
    }
    if (is_map(type)) return map_name(type, "copy_");
    return is_list(type) ? list_name(type, "copy_") : struct_text(type, "copy_s_");
}

static const char *text_func(Type type) {
    if (is_opt(type)) {
        char *buffer = next_type_buffer();
        snprintf(buffer, sizeof(type_buffer[0]), "str_%s", c_type(type));
        return buffer;
    }
    if (is_map(type)) return map_name(type, "str_");
    return is_list(type) ? list_name(type, "str_") : struct_text(type, "str_");
}

static const Expr *place_root(const Expr *expr) {
    while (expr->kind == EXPR_FIELD || expr->kind == EXPR_INDEX) expr = expr->left;
    return expr;
}

static int check_changeable(Gen *gen, const Expr *place, int line) {
    const Expr *root = place_root(place);
    if (!is_place(place) || root->kind != EXPR_NAME) {
        error(gen, line, "only values stored in a variable can be changed%s%s", "", "");
        return 0;
    }
    Local *local = find_local(gen, root->token);
    if (local != NULL && !local->is_var) {
        error(gen, line, "'%s' cannot change, declare it with 'var' instead of 'let'%s", text(root->token, 0), "");
        return 0;
    }
    return 1;
}

static const char *str_fields[] = { "length", "bytes" };
static const char *str_methods[] = { "upper", "lower", "trim", "has", "starts_with", "ends_with", "replace",
                                     "slice", "repeat", "split", "chars", "index_of", "to_int" };
#define STR_METHOD_COUNT 13
static const char *list_methods[] = { "add", "remove", "has", "clear", "join" };
static const char *map_methods[] = { "has", "remove", "clear", "keys", "values", "get" };

static int is_one_of(Token name, const char **list, int count) {
    for (int i = 0; i < count; i++) {
        if (token_is(name, list[i])) return 1;
    }
    return 0;
}

/* The closest field or method of str, a list or a map, for "Did you mean ...?" */
static const char *member_hint(Type object, Token name) {
    Hint hint;
    hint_start(&hint);
    static const char *length_only[] = { "length" };
    if (is_map(object)) {
        hint_add_list(&hint, name, length_only, 1);
        hint_add_list(&hint, name, map_methods, 6);
    } else if (is_list(object)) {
        hint_add_list(&hint, name, length_only, 1);
        hint_add_list(&hint, name, list_methods, 5);
    } else if (object == TYPE_STR) {
        hint_add_list(&hint, name, str_fields, 2);
        hint_add_list(&hint, name, str_methods, STR_METHOD_COUNT);
    }
    return hint_text(&hint);
}

/* "[str] has no 'lenght'. Did you mean 'length'?" */
static void no_member(Gen *gen, Type object, Token name) {
    char what[160];
    snprintf(what, sizeof(what), "%.60s has no '%.80s'", type_name(object), text(name, 0));
    error(gen, name.line, "%s%s", what, member_hint(object, name));
}

static const Param *find_field(const StructDecl *decl, Token name) {
    for (int i = 0; i < decl->field_count; i++) {
        if (same_name(decl->fields[i].name, name)) return &decl->fields[i];
    }
    return NULL;
}

static Type check_field(Gen *gen, const Expr *expr) {
    Type object = check_expr(gen, expr->left);
    if (object == TYPE_ERROR) return TYPE_ERROR;
    Token name = expr->token;

    if (is_struct(object)) {
        const StructDecl *decl = struct_of(object);
        const Param *field = find_field(decl, name);
        if (field == NULL) {
            Hint hint;
            hint_start(&hint);
            for (int i = 0; i < decl->field_count; i++) {
                hint_add(&hint, name.start, name.length, decl->fields[i].name.start, decl->fields[i].name.length);
            }
            char what[160];
            snprintf(what, sizeof(what), "%.60s has no field '%.80s'", type_name(object), text(name, 0));
            error(gen, name.line, "%s%s", what, hint_text(&hint));
            return TYPE_ERROR;
        }
        Type type = type_from_token(gen, field->type);
        info_value(name, type, "");
        return type;
    }

    if (is_map(object)) {
        if (token_is(name, "length")) return TYPE_INT;
        if (is_one_of(name, map_methods, 6)) {
            error(gen, name.line, "'%s' is a function, call it with %s()", text(name, 0), text(name, 1));
            return TYPE_ERROR;
        }
        no_member(gen, object, name);
        return TYPE_ERROR;
    }

    if (is_list(object)) {
        if (token_is(name, "length")) return TYPE_INT;
        if (is_one_of(name, list_methods, 5)) {
            error(gen, name.line, "'%s' is a function, call it with %s()", text(name, 0), text(name, 1));
            return TYPE_ERROR;
        }
        no_member(gen, object, name);
        return TYPE_ERROR;
    }

    if (object != TYPE_STR) {
        no_member(gen, object, name);
        return TYPE_ERROR;
    }
    if (is_one_of(name, str_fields, 2)) return TYPE_INT;
    if (is_one_of(name, str_methods, STR_METHOD_COUNT)) {
        error(gen, name.line, "'%s' is a function, call it with %s()", text(name, 0), text(name, 1));
        return TYPE_ERROR;
    }
    no_member(gen, object, name);
    return TYPE_ERROR;
}

static Type check_method(Gen *gen, const Expr *expr) {
    const Expr *field = expr->left;
    Token name = field->token;
    Type object = check_expr(gen, field->left);
    if (object == TYPE_ERROR) return TYPE_ERROR;

    if (is_map(object)) {
        if (token_is(name, "length")) {
            error(gen, name.line, "'%s' is not a function, use it without ()%s", text(name, 0), "");
            return TYPE_ERROR;
        }
        if (!is_one_of(name, map_methods, 6)) {
            no_member(gen, object, name);
            return TYPE_ERROR;
        }
        int takes_key = token_is(name, "has") || token_is(name, "remove") || token_is(name, "get");
        if (expr->arg_count != (takes_key ? 1 : 0)) {
            error(gen, name.line, "'%s' expects %s", text(name, 0), takes_key ? "a key" : "no values");
            return TYPE_ERROR;
        }
        if (takes_key) {
            expect_type(gen, name.line, key_of(object), check_expr(gen, expr->args[0]));
            if (token_is(name, "remove")) check_changeable(gen, field->left, name.line);
            if (token_is(name, "get")) return opt_of(value_of(object));
            return token_is(name, "has") ? TYPE_BOOL : TYPE_VOID;
        }
        if (token_is(name, "clear")) {
            check_changeable(gen, field->left, name.line);
            return TYPE_VOID;
        }
        return list_of(token_is(name, "keys") ? key_of(object) : value_of(object));
    }

    if (is_list(object)) {
        Type elem = elem_of(object);
        if (token_is(name, "length")) {
            error(gen, name.line, "'%s' is not a function, use it without ()%s", text(name, 0), "");
            return TYPE_ERROR;
        }
        if (!is_one_of(name, list_methods, 5)) {
            no_member(gen, object, name);
            return TYPE_ERROR;
        }

        int wanted = token_is(name, "clear") ? 0 : 1;
        if (expr->arg_count != wanted) {
            error(gen, name.line, "'%s' expects %s", text(name, 0), wanted ? "1 value" : "no values");
            return TYPE_ERROR;
        }
        Type arg = wanted ? check_expr(gen, expr->args[0]) : TYPE_VOID;

        if (token_is(name, "join")) {
            if (elem != TYPE_STR) {
                error(gen, name.line, "'join' only works on lists of str%s%s", "", "");
                return TYPE_ERROR;
            }
            expect_type(gen, name.line, TYPE_STR, arg);
            return TYPE_STR;
        }

        if (token_is(name, "has")) {
            if (elem != TYPE_INT && elem != TYPE_BOOL && elem != TYPE_STR) {
                error(gen, name.line, "'has' only works on lists of int, bool or str%s%s", "", "");
                return TYPE_ERROR;
            }
            expect_type(gen, name.line, elem, arg);
            return TYPE_BOOL;
        }

        if (!check_changeable(gen, field->left, name.line)) return TYPE_ERROR;

        if (token_is(name, "add")) {
            expect_type(gen, name.line, elem, arg);
            return TYPE_VOID;
        }
        if (token_is(name, "remove")) {
            expect_type(gen, name.line, TYPE_INT, arg);
            return elem;
        }
        return TYPE_VOID;
    }

    if (object != TYPE_STR) {
        no_member(gen, object, name);
        return TYPE_ERROR;
    }
    if (is_one_of(name, str_fields, 2)) {
        error(gen, name.line, "'%s' is not a function, use it without ()%s", text(name, 0), "");
        return TYPE_ERROR;
    }
    if (!is_one_of(name, str_methods, STR_METHOD_COUNT)) {
        no_member(gen, object, name);
        return TYPE_ERROR;
    }

    /* What each method takes: s = str, i = int */
    const char *takes = "";
    if (token_is(name, "has") || token_is(name, "starts_with") || token_is(name, "ends_with") ||
        token_is(name, "split") || token_is(name, "index_of")) takes = "s";
    else if (token_is(name, "replace")) takes = "ss";
    else if (token_is(name, "slice")) takes = "ii";
    else if (token_is(name, "repeat")) takes = "i";
    if (expr->arg_count != (int)strlen(takes)) {
        char wanted[64];
        snprintf(wanted, sizeof(wanted), "%d value%s", (int)strlen(takes), strlen(takes) == 1 ? "" : "s");
        error(gen, name.line, "'%s' expects %s", text(name, 0), strlen(takes) == 0 ? "no values" : wanted);
        return TYPE_ERROR;
    }
    for (int i = 0; i < expr->arg_count; i++) {
        expect_type(gen, name.line, takes[i] == 's' ? TYPE_STR : TYPE_INT, check_expr(gen, expr->args[i]));
    }

    if (token_is(name, "has") || token_is(name, "starts_with") || token_is(name, "ends_with")) return TYPE_BOOL;
    if (token_is(name, "split") || token_is(name, "chars")) return list_of(TYPE_STR);
    if (token_is(name, "index_of")) return opt_of(TYPE_INT);
    if (token_is(name, "to_int")) return res_of(TYPE_INT, TYPE_STR);
    return TYPE_STR;
}

/* Calling a value of a function type, like f(2) with f: fn(int): int. */
/* Memory the checks keep until the compiler ends (the rewritten app.start() and { } calls). */
static void **kept = NULL;
static int kept_count = 0;
static int kept_capacity = 0;

static void free_kept(void) {
    for (int i = 0; i < kept_count; i++) free(kept[i]);
    free(kept);
    kept = NULL;
    kept_count = kept_capacity = 0;
}

static void *keep_alloc(size_t size) {
    if (kept_count == kept_capacity) {
        int capacity = kept_capacity == 0 ? 16 : kept_capacity * 2;
        void **bigger = realloc(kept, sizeof(void *) * (size_t)capacity);
        if (bigger == NULL) return NULL;
        if (kept == NULL) atexit(free_kept);
        kept = bigger;
        kept_capacity = capacity;
    }
    void *memory = malloc(size);
    if (memory != NULL) kept[kept_count++] = memory;
    return memory;
}

/* novo_cliente({ token: t }): where a struct is expected, "{ name: value }" is that struct,
   as if it were written Opcoes { token: t }. Everywhere else it stays a map, as before. */
static void as_struct(Gen *gen, const Expr *value, Type wanted) {
    if (value == NULL || value->kind != EXPR_MAP) return;
    if (is_opt(wanted)) wanted = inner_of(wanted);
    if (!is_struct(wanted)) return;
    for (int i = 0; i < value->arg_count; i++) {
        if (value->keys[i]->kind != EXPR_NAME) return;   /* {"token": t} stays a map */
    }
    Expr *expr = (Expr *)value;
    Token *names = keep_alloc(sizeof(Token) * (size_t)(expr->arg_count > 0 ? expr->arg_count : 1));
    if (names == NULL) return;
    for (int i = 0; i < expr->arg_count; i++) names[i] = expr->keys[i]->token;
    int line = expr->token.line;
    expr->kind = EXPR_STRUCT;
    expr->names = names;
    expr->keys = NULL;
    expr->token = struct_of(wanted)->name;
    expr->token.line = line;
    (void)gen;
}

static Type check_value_call(Gen *gen, const Expr *expr, Type type) {
    int line = expr->token.line;
    const FnType *fn = fn_of(type);
    if (fn->param_count != expr->arg_count) {
        char detail[64];
        snprintf(detail, sizeof(detail), "%d value%s but got %d", fn->param_count, fn->param_count == 1 ? "" : "s",
                 expr->arg_count);
        error(gen, line, "this function expects %s%s", detail, "");
        return TYPE_ERROR;
    }
    for (int i = 0; i < expr->arg_count; i++) {
        as_struct(gen, expr->args[i], fn->params[i]);
        expect_type(gen, line, fn->params[i], check_expr(gen, expr->args[i]));
    }
    return fn->result;
}

/* p.handler(x): a struct field that holds a function. Returns its type, or TYPE_ERROR. */
static Type field_fn_type(Gen *gen, const Expr *callee) {
    if (callee->kind != EXPR_FIELD) return TYPE_ERROR;
    Type object = check_expr(gen, callee->left);
    if (!is_struct(object)) return TYPE_ERROR;
    const Param *field = find_field(struct_of(object), callee->token);
    if (field == NULL) return TYPE_ERROR;
    Type type = type_from_token(gen, field->type);
    return is_fn(type) ? type : TYPE_ERROR;
}

/* The part of "jabcord.run" after the last dot: "run". */
static Token last_part(Token name) {
    for (int i = name.length - 1; i >= 0; i--) {
        if (name.start[i] == '.') {
            Token part = name;
            part.start += i + 1;
            part.length -= i + 1;
            return part;
        }
    }
    return name;
}

/* fn dobro(x: int) { return x * 2 } returns int: a function without a written return type
   takes the type of its first "return value". To know it before the function is used, its body
   is checked once on its own, writing the C nowhere. */
static Type *infer_result = NULL;
static char *infer_state = NULL;   /* 0 not yet, 1 being worked out, 2 known, 3 known from a return already seen */
static int infer_current = -1;     /* the function being worked out */

static void emit_block(Gen *gen, const Block *block);

static int returns_value(const Block *block) {
    for (int i = 0; i < block->count; i++) {
        const Stmt *stmt = block->items[i];
        if (stmt->kind == STMT_RETURN && stmt->value != NULL) return 1;
        if (returns_value(&stmt->body)) return 1;
        if (stmt->has_else && returns_value(&stmt->else_body)) return 1;
    }
    return 0;
}

static Type fn_result(Gen *gen, const FnDecl *fn) {
    if (fn->has_return_type) return type_from_token(gen, fn->return_type);
    if (fn->is_extern || infer_state == NULL || !returns_value(&fn->body)) return TYPE_VOID;

    int index = (int)(fn - gen->program->fns);
    /* fib(n - 1) inside fib: fine once "return n" has already said it is an int */
    if (infer_state[index] == 2 || infer_state[index] == 3) return infer_result[index];
    if (infer_state[index] == 1) {
        char what[220];
        snprintf(what, sizeof(what), "'%.60s' calls itself, so write its return type: fn %.60s(...): int", text(fn->name, 0),
                 text(last_part(fn->name), 1));
        error(gen, fn->name.line, "%s%s", what, "");
        return TYPE_ERROR;
    }
    infer_state[index] = 1;

#ifdef _WIN32
    FILE *sink = fopen("NUL", "w");
#else
    FILE *sink = fopen("/dev/null", "w");
#endif
    Gen *saved = malloc(sizeof(Gen));
    if (sink == NULL || saved == NULL) {
        if (sink != NULL) fclose(sink);
        free(saved);
        infer_state[index] = 2;
        infer_result[index] = TYPE_ERROR;
        return TYPE_ERROR;
    }
    *saved = *gen;
    gen->out = sink;
    gen->path = fn->path;
    gen->local_count = 0;
    gen->depth = 0;
    gen->loop_depth = 0;
    gen->hoisted_count = 0;
    gen->catch_root = NULL;
    gen->return_type = TYPE_INFER;
    gen->in_anon = fn->is_anon;
    int outer = infer_current;
    infer_current = index;

    begin_scope(gen);
    for (int p = 0; p < fn->param_count; p++) {
        declare(gen, fn->params[p].name, type_from_token(gen, fn->params[p].type), 0);
    }
    gen->depth--;
    emit_block(gen, &fn->body);
    gen->depth++;
    end_scope(gen);

    infer_current = outer;
    Type result = gen->return_type == TYPE_INFER ? TYPE_VOID : gen->return_type;
    int had_error = gen->had_error;
    fclose(sink);
    *gen = *saved;
    free(saved);
    gen->had_error |= had_error;
    infer_state[index] = 2;
    infer_result[index] = result;
    return result;
}

/* The calls written as app.start(x), to count the values as the user wrote them in errors. */
static const Expr *method_calls[256];
static int method_call_count = 0;

static int is_method_call(const Expr *expr) {
    for (int i = 0; i < method_call_count; i++) {
        if (method_calls[i] == expr) return 1;
    }
    return 0;
}

/* app.start(x) is start(app, x): any function whose first parameter is the struct.
   It can come from the same file or, when it is pub, from a module, so bot.run() finds jabcord.run.
   Returns 1 when the call was turned into a normal call, 0 when nothing fits (an error was reported). */
static int struct_method(Gen *gen, Expr *expr, Type object) {
    Expr *field = expr->left;
    Token method = field->token;
    const FnDecl *found = NULL;
    int count = 0;
    Hint hint;
    hint_start(&hint);

    for (int i = 0; i < gen->program->fn_count; i++) {
        const FnDecl *fn = &gen->program->fns[i];
        if (fn->param_count == 0 || fn->is_extern) continue;
        if (!fn->is_pub && fn->path != gen->path && (fn->path == NULL || gen->path == NULL || strcmp(fn->path, gen->path) != 0)) continue;
        if (type_from_token(gen, fn->params[0].type) != object) continue;
        Token short_name = last_part(fn->name);
        if (same_name(short_name, method)) {
            if (found == NULL || !same_name(found->name, fn->name)) count++;
            found = fn;
        } else {
            hint_add(&hint, method.start, method.length, short_name.start, short_name.length);
        }
    }

    const StructDecl *decl = struct_of(object);
    if (found == NULL) {
        for (int i = 0; i < decl->field_count; i++) {
            hint_add(&hint, method.start, method.length, decl->fields[i].name.start, decl->fields[i].name.length);
        }
        char what[200];
        snprintf(what, sizeof(what), "%.60s has no field or function '%.80s'", type_name(object), text(method, 0));
        error(gen, method.line, "%s%s", what, hint_text(&hint));
        return 0;
    }
    if (count > 1) {
        char what[200];
        snprintf(what, sizeof(what), "more than one function '%.60s' takes a %.60s", text(method, 0), type_name(object));
        error(gen, method.line, "%s, call it with its module name%s", what, "");
        return 0;
    }

    info_fn(gen, method, found);

    /* rewrite app.start(x) as start(app, x) */
    Expr **args = keep_alloc(sizeof(Expr *) * (size_t)(expr->arg_count + 1));
    if (args == NULL) return 0;
    args[0] = field->left;
    for (int i = 0; i < expr->arg_count; i++) args[i + 1] = expr->args[i];
    expr->args = args;
    expr->arg_count++;
    field->kind = EXPR_NAME;
    field->token = found->name;
    field->token.line = method.line;
    field->left = NULL;
    if (method_call_count < 256) method_calls[method_call_count++] = expr;
    return 1;
}

static Type check_call(Gen *gen, const Expr *expr) {
    int line = expr->token.line;
    Token name = expr->left->token;

    if (expr->left->kind == EXPR_FIELD) {
        Type type = field_fn_type(gen, expr->left);
        if (type != TYPE_ERROR) return check_value_call(gen, expr, type);
        Type object = check_expr(gen, expr->left->left);
        if (object == TYPE_ERROR) return TYPE_ERROR;
        if (is_struct(object)) {
            if (!struct_method(gen, (Expr *)expr, object)) return TYPE_ERROR;
            return check_call(gen, expr);
        }
        return check_method(gen, expr);
    }
    if (expr->left->kind != EXPR_NAME) {
        Type type = check_expr(gen, expr->left);
        if (type == TYPE_ERROR) return TYPE_ERROR;
        if (is_fn(type)) return check_value_call(gen, expr, type);
        error(gen, line, "%s can't be called like a function%s", type_name(type), "");
        return TYPE_ERROR;
    }

    Local *local = find_local(gen, name);
    if (local != NULL) {
        if (local->type == TYPE_ERROR) return TYPE_ERROR;   /* already reported where it was made */
        if (is_fn(local->type)) return check_value_call(gen, expr, local->type);
        error(gen, line, "'%s' is %s, not a function", text(name, 0), type_name(local->type));
        return TYPE_ERROR;
    }

    if (token_is(name, "input")) {
        if (expr->arg_count > 1) {
            error(gen, line, "input takes at most one text%s%s", "", "");
            return TYPE_ERROR;
        }
        if (expr->arg_count == 1) {
            Type type = check_expr(gen, expr->args[0]);
            if (type != TYPE_ERROR && type != TYPE_STR) {
                error(gen, line, "input expects a str but got %s%s", type_name(type), "");
            }
        }
        return TYPE_STR;
    }

    if (token_is(name, "error") && find_fn(gen, name) == NULL) {
        error(gen, line, "error(...) only works in 'return error(...)'%s%s", "", "");
        return TYPE_ERROR;
    }

    if (token_is(name, "print")) {
        if (expr->arg_count != 1) {
            error(gen, line, "print takes exactly one value%s%s", "", "");
            return TYPE_ERROR;
        }
        Type type = check_expr(gen, expr->args[0]);
        if (type == TYPE_VOID) {
            error(gen, line, "this has no value to print%s%s", "", "");
            return TYPE_ERROR;
        }
        if (is_res(type)) {
            error(gen, line, "this can fail: handle the error with '?' or 'catch' before printing it%s%s", "", "");
            return TYPE_ERROR;
        }
        if (type == TYPE_NONE) {
            error(gen, line, "none has no type here: store it in a variable like 'let x: int? = none'%s%s", "", "");
            return TYPE_ERROR;
        }
        return type == TYPE_ERROR ? TYPE_ERROR : TYPE_VOID;
    }

    const FnDecl *fn = find_fn(gen, name);
    if (fn == NULL) {
        unknown_name(gen, line, name, 1);
        return TYPE_ERROR;
    }
    info_fn(gen, written_at(expr->left), fn);
    if (fn->param_count != expr->arg_count) {
        int self = is_method_call(expr);   /* app.start(x): the app doesn't count */
        int wanted = fn->param_count - self;
        char detail[64];
        snprintf(detail, sizeof(detail), "%d value%s but got %d", wanted, wanted == 1 ? "" : "s", expr->arg_count - self);
        error(gen, line, "'%s' expects %s", text(name, 0), detail);
        return TYPE_ERROR;
    }
    for (int i = 0; i < expr->arg_count; i++) {
        Type wanted = type_from_token(gen, fn->params[i].type);
        as_struct(gen, expr->args[i], wanted);
        Type given = check_expr(gen, expr->args[i]);
        expect_type(gen, line, wanted, given);
    }
    return fn_result(gen, fn);
}

/* web.Html, the type of <p>...</p> in the code (jabu/web) */
static int is_html(Type type) {
    return is_struct(type) && token_is(struct_of(type)->name, "std.web.Html");
}

/* Whether a value of this type can be JSON. */
static int json_type(Gen *gen, Type type, int depth) {
    if (type == TYPE_INT || type == TYPE_BOOL || type == TYPE_STR || type == TYPE_EMPTY_LIST || type == TYPE_EMPTY_MAP) return 1;
    if (is_opt(type)) return json_type(gen, inner_of(type), depth);
    if (is_list(type)) return json_type(gen, elem_of(type), depth);
    if (is_map(type)) return json_type(gen, value_of(type), depth);
    if (!is_struct(type)) return 0;
    if (depth > 16) return 1;   /* a struct with a list of itself: the other fields were already seen */
    const StructDecl *decl = struct_of(type);
    for (int i = 0; i < decl->field_count; i++) {
        if (!json_type(gen, type_from_token(gen, decl->fields[i].type), depth + 1)) return 0;
    }
    return 1;
}

static int is_html_list(Type type) {
    return is_list(type) && is_html(elem_of(type));
}

static Type check_expr(Gen *gen, const Expr *expr) {
    int line = expr->token.line;

    switch (expr->kind) {
        case EXPR_INT: {
            const char *max = "9223372036854775807";
            int max_length = (int)strlen(max);
            const char *digits = expr->token.start;
            int length = expr->token.length;
            while (length > 1 && *digits == '0') {
                digits++;
                length--;
            }
            if (length > max_length || (length == max_length && memcmp(digits, max, (size_t)length) > 0)) {
                error(gen, line, "the number %s is too big for int%s", text(expr->token, 0), "");
                return TYPE_ERROR;
            }
            return TYPE_INT;
        }
        case EXPR_STRING: return TYPE_STR;
        case EXPR_BOOL: return TYPE_BOOL;

        case EXPR_NAME: {
            Local *local = find_local(gen, expr->token);
            if (local != NULL) {
                info_value(expr->token, local->type, local->is_var ? "var " : "");
                return local->type;
            }
            const FnDecl *fn = find_fn(gen, expr->token);
            if (fn != NULL) {
                if (!fn->is_anon) info_fn(gen, written_at(expr), fn);
                return type_of_fn(gen, fn);
            }
            if (token_is(expr->token, "print") || token_is(expr->token, "input")) {
                error(gen, line, "'%s' can only be called, not used as a value%s", text(expr->token, 0), "");
                return TYPE_ERROR;
            }
            unknown_name(gen, line, expr->token, 0);
            return TYPE_ERROR;
        }

        case EXPR_UNARY: {
            Type type = check_expr(gen, expr->right);
            if (type == TYPE_ERROR) return TYPE_ERROR;
            Type wanted = expr->token.kind == TOKEN_MINUS ? TYPE_INT : TYPE_BOOL;
            if (type != wanted) {
                error(gen, line, "expected %s but got %s", type_name(wanted), type_name(type));
                return TYPE_ERROR;
            }
            return wanted;
        }

        case EXPR_BINARY: {
            Type left = check_expr(gen, expr->left);
            Type right = check_expr(gen, expr->right);
            if (left == TYPE_ERROR || right == TYPE_ERROR) return TYPE_ERROR;

            switch (expr->token.kind) {
                case TOKEN_AND:
                case TOKEN_OR:
                    if (left != TYPE_BOOL || right != TYPE_BOOL) {
                        error(gen, line, "'%s' needs two bools, got %s", expr->token.kind == TOKEN_AND ? "and" : "or",
                              left != TYPE_BOOL ? type_name(left) : type_name(right));
                        return TYPE_ERROR;
                    }
                    return TYPE_BOOL;
                case TOKEN_QUESTION_QUESTION:
                    if (!is_opt(left)) {
                        error(gen, line, "'?\?' needs an optional value on the left, like int?, got %s%s", type_name(left), "");
                        return TYPE_ERROR;
                    }
                    expect_type(gen, line, inner_of(left), right);
                    return inner_of(left);
                case TOKEN_EQUAL_EQUAL:
                case TOKEN_BANG_EQUAL:
                    if ((is_opt(left) && right == TYPE_NONE) || (left == TYPE_NONE && is_opt(right))) return TYPE_BOOL;
                    if (left == TYPE_NONE || right == TYPE_NONE) {
                        error(gen, line, "only an optional value (like int?) can be compared with none, got %s%s",
                              type_name(left == TYPE_NONE ? right : left), "");
                        return TYPE_ERROR;
                    }
                    if (is_opt(left) || is_res(left)) {
                        error(gen, line, "compare %s with none, or use 'if let' to get its value%s", type_name(left), "");
                        return TYPE_ERROR;
                    }
                    if (left != right) {
                        error(gen, line, "cannot compare %s with %s", type_name(left), type_name(right));
                        return TYPE_ERROR;
                    }
                    if (is_struct(left) || is_list(left) || left == TYPE_EMPTY_LIST || is_map(left) || left == TYPE_EMPTY_MAP) {
                        error(gen, line, "cannot compare %s with == yet%s", type_name(left), "");
                        return TYPE_ERROR;
                    }
                    return TYPE_BOOL;
                case TOKEN_LESS:
                case TOKEN_LESS_EQUAL:
                case TOKEN_GREATER:
                case TOKEN_GREATER_EQUAL:
                    /* numbers by value, text in alphabetical (byte) order */
                    if (!((left == TYPE_INT && right == TYPE_INT) || (left == TYPE_STR && right == TYPE_STR))) {
                        error(gen, line, "can only compare two numbers or two texts, got %s and %s", type_name(left), type_name(right));
                        return TYPE_ERROR;
                    }
                    return TYPE_BOOL;
                case TOKEN_PLUS:
                    if (left == TYPE_STR && right == TYPE_STR) return TYPE_STR;
                    if (left == TYPE_STR || right == TYPE_STR) {
                        error(gen, line, "cannot add %s and %s, use \"{}\" to put values in text", type_name(left), type_name(right));
                        return TYPE_ERROR;
                    }
                    if (left != TYPE_INT || right != TYPE_INT) {
                        error(gen, line, "math needs numbers, got %s and %s", type_name(left), type_name(right));
                        return TYPE_ERROR;
                    }
                    return TYPE_INT;
                default:
                    if (left != TYPE_INT || right != TYPE_INT) {
                        error(gen, line, "math needs numbers, got %s and %s", type_name(left), type_name(right));
                        return TYPE_ERROR;
                    }
                    return TYPE_INT;
            }
        }

        case EXPR_CALL:
            return check_call(gen, expr);

        case EXPR_FIELD:
            return check_field(gen, expr);

        case EXPR_NONE:
            return TYPE_NONE;

        case EXPR_TRY: {
            /* x? : the value, or leave the function with the error (or none) */
            Type type = check_expr(gen, expr->left);
            if (type == TYPE_ERROR) return TYPE_ERROR;
            if (is_opt(type)) {
                if (!is_opt(gen->return_type)) {
                    error(gen, line, "'?' on %s only works in a function that returns an optional value%s", type_name(type), "");
                    return TYPE_ERROR;
                }
                return inner_of(type);
            }
            if (is_res(type)) {
                if (!is_res(gen->return_type) || fail_of(gen->return_type) != fail_of(type)) {
                    error(gen, line, "'?' passes the error up, so this function must return '! %s'%s", type_name(fail_of(type)), "");
                    return TYPE_ERROR;
                }
                return ok_of(type);
            }
            error(gen, line, "'?' needs something that can fail or be none, got %s%s", type_name(type), "");
            return TYPE_ERROR;
        }

        case EXPR_CATCH: {
            Type type = check_expr(gen, expr->left);
            if (type == TYPE_ERROR) return TYPE_ERROR;
            if (!is_res(type)) {
                error(gen, line, "'catch' needs something that can fail (a type with '!'), got %s%s", type_name(type), "");
                return TYPE_ERROR;
            }
            if (expr->block == NULL) {
                if (ok_of(type) == TYPE_VOID) {
                    error(gen, line, "this gives back nothing, so use 'catch e { ... }' instead of a value%s%s", "", "");
                    return TYPE_ERROR;
                }
                expect_type(gen, line, ok_of(type), check_expr(gen, expr->right));
                return ok_of(type);
            }
            if (gen->catch_root != expr) {
                error(gen, line, "'catch' with a block must be the whole value, like 'let x = f() catch e { ... }'%s%s", "", "");
                return TYPE_ERROR;
            }
            return ok_of(type);
        }

        case EXPR_MAP: {
            if (expr->arg_count == 0) return TYPE_EMPTY_MAP;
            Type key = check_expr(gen, expr->keys[0]);
            Type value = check_expr(gen, expr->args[0]);
            int ok = key != TYPE_ERROR && value != TYPE_ERROR;
            if (ok && key != TYPE_INT && key != TYPE_STR) {
                error(gen, line, "map keys must be int or str, not %s%s", type_name(key), "");
                ok = 0;
            }
            if (ok && (value == TYPE_VOID || value == TYPE_EMPTY_LIST || value == TYPE_EMPTY_MAP)) {
                error(gen, line, "cannot tell the type of this map from its first value%s%s", "", "");
                ok = 0;
            }
            for (int i = 1; i < expr->arg_count; i++) {
                Type k = check_expr(gen, expr->keys[i]);
                Type v = check_expr(gen, expr->args[i]);
                if (ok && !assignable(key, k)) {
                    error(gen, line, "all keys of a map must have the same type, expected %s but got %s", type_name(key), type_name(k));
                    ok = 0;
                }
                if (ok && !assignable(value, v)) {
                    error(gen, line, "all values of a map must have the same type, expected %s but got %s", type_name(value), type_name(v));
                    ok = 0;
                }
            }
            if (!ok) return TYPE_ERROR;
            Type map = map_of(key, value);
            if (map == TYPE_ERROR) error(gen, line, "too many kinds of maps in one program%s%s", "", "");
            return map;
        }

        case EXPR_LIST: {
            if (expr->arg_count == 0) return TYPE_EMPTY_LIST;
            Type first = check_expr(gen, expr->args[0]);
            int ok = first != TYPE_ERROR;
            int folder = expr->has_name == 2;   /* eventos.evento(), one call per file of a folder */
            if (folder && first == TYPE_VOID) {
                error(gen, line, "'%s()' gives nothing back, so it can't be a value: call it alone on its line to run it in every file%s",
                      text(expr->name, 0), "");
                ok = 0;
            } else if (first == TYPE_VOID || first == TYPE_EMPTY_LIST) {
                error(gen, line, "cannot tell the type of this list from its first item%s%s", "", "");
                ok = 0;
            }
            for (int i = 1; i < expr->arg_count; i++) {
                Type item = check_expr(gen, expr->args[i]);
                if (ok && !assignable(first, item) && folder) {
                    char a[256];
                    snprintf(a, sizeof(a), "%s", text(expr->args[0]->left->token, 0));
                    error(gen, line, "the files of the folder give different types in %s():%s",
                          text(expr->name, 0), "");
                    fprintf(stderr, "    %s() gives %s\n", a, type_name(first));
                    fprintf(stderr, "    %s() gives %s\n", text(expr->args[i]->left->token, 1), type_name(item));
                    ok = 0;
                } else if (ok && !assignable(first, item)) {
                    error(gen, line, "all items of a list must have the same type, expected %s but got %s", type_name(first), type_name(item));
                    ok = 0;
                }
            }
            if (!ok) return TYPE_ERROR;
            Type list = list_of(first);
            if (list == TYPE_ERROR) {
                error(gen, line, "too many kinds of lists in one program%s%s", "", "");
            }
            return list;
        }

        case EXPR_INDEX: {
            Type list = check_expr(gen, expr->left);
            Type index = check_expr(gen, expr->right);
            if (list == TYPE_ERROR) return TYPE_ERROR;
            if (is_map(list)) {
                if (index != TYPE_ERROR && index != key_of(list)) {
                    error(gen, line, "the keys of this map are %s, got %s", type_name(key_of(list)), type_name(index));
                }
                return value_of(list);
            }
            if (!is_list(list)) {
                error(gen, line, "only lists and maps can be indexed with [], got %s%s", type_name(list), "");
                return TYPE_ERROR;
            }
            if (index != TYPE_ERROR && index != TYPE_INT) {
                error(gen, line, "a list index must be an int, got %s%s", type_name(index), "");
            }
            return elem_of(list);
        }

        case EXPR_STRUCT: {
            Type type = type_from_token(gen, expr->token);
            if (type == TYPE_ERROR) return TYPE_ERROR;
            if (!is_struct(type)) {
                error(gen, line, "'%s' is not a struct%s", text(expr->token, 0), "");
                return TYPE_ERROR;
            }
            const StructDecl *decl = struct_of(type);
            int ok = 1;

            for (int i = 0; i < expr->arg_count; i++) {
                Token name = expr->names[i];
                const Param *field = find_field(decl, name);
                if (field != NULL) {
                    as_struct(gen, expr->args[i], type_from_token(gen, field->type));
                    info_value(name, type_from_token(gen, field->type), "");
                }
                Type given = check_expr(gen, expr->args[i]);
                if (field == NULL) {
                    Hint hint;
                    hint_start(&hint);
                    for (int f = 0; f < decl->field_count; f++) {
                        hint_add(&hint, name.start, name.length, decl->fields[f].name.start, decl->fields[f].name.length);
                    }
                    char what[160];
                    snprintf(what, sizeof(what), "%.60s has no field '%.80s'", type_name(type), text(name, 0));
                    error(gen, name.line, "%s%s", what, hint_text(&hint));
                    ok = 0;
                    continue;
                }
                for (int j = 0; j < i; j++) {
                    if (same_name(expr->names[j], name)) {
                        error(gen, name.line, "field '%s' is set twice%s", text(name, 0), "");
                        ok = 0;
                    }
                }
                Type wanted = type_from_token(gen, field->type);
                if (!assignable(wanted, given)) {
                    error(gen, name.line, "expected %s but got %s", type_name(wanted), type_name(given));
                    ok = 0;
                }
            }

            for (int f = 0; f < decl->field_count; f++) {
                int found = 0;
                for (int i = 0; i < expr->arg_count; i++) {
                    if (same_name(expr->names[i], decl->fields[f].name)) found = 1;
                }
                if (!found && decl->fields[f].value == NULL) {
                    error(gen, line, "missing field '%s' in %s", text(decl->fields[f].name, 0), type_name(type));
                    ok = 0;
                }
            }
            return ok ? type : TYPE_ERROR;
        }

        case EXPR_INTERP: {
            Type result = TYPE_STR;
            for (int i = 0; i < expr->arg_count; i++) {
                Type part = check_expr(gen, expr->args[i]);
                if (part == TYPE_VOID) {
                    error(gen, line, "this has no value to put in the text%s%s", "", "");
                    result = TYPE_ERROR;
                } else if (is_res(part)) {
                    error(gen, line, "this can fail: handle the error with '?' or 'catch' before putting it in text%s%s", "", "");
                    result = TYPE_ERROR;
                } else if (part == TYPE_NONE) {
                    error(gen, line, "none has no type here%s%s", "", "");
                    result = TYPE_ERROR;
                } else if (part == TYPE_ERROR) {
                    result = TYPE_ERROR;
                }
            }
            return result;
        }

        case EXPR_HTML: {
            Type type = check_expr(gen, expr->left);
            if (type == TYPE_ERROR) return TYPE_ERROR;
            if (expr->html == HTML_JSON) {
                if (json_type(gen, type, 0)) return TYPE_STR;
                error(gen, line, "%s can't go to JavaScript: only text, numbers, bools, lists, maps and structs of those%s", type_name(type), "");
                return TYPE_ERROR;
            }
            if (type == TYPE_VOID) {
                error(gen, line, "this has no value to put in the HTML%s%s", "", "");
            } else if (is_res(type)) {
                error(gen, line, "this can fail: handle the error with '?' or 'catch' before putting it in the HTML%s%s", "", "");
            } else if (is_opt(type) || type == TYPE_NONE) {
                error(gen, line, "this can be none: use '?\?', or {if let x = ...} in the HTML%s%s", "", "");
            } else if (expr->html != HTML_CONTENT && (is_html(type) || is_html_list(type))) {
                error(gen, line, "HTML can't go inside an attribute%s%s", "", "");
            } else {
                return TYPE_STR;
            }
            return TYPE_ERROR;
        }
    }
    return TYPE_ERROR;
}

static void emit_expr(Gen *gen, const Expr *expr);

static void emit_place(Gen *gen, const Expr *expr) {
    if (gen->had_error) return;
    if (expr->kind == EXPR_FIELD) {
        fprintf(gen->out, "(");
        emit_place(gen, expr->left);
        fprintf(gen->out, ").m_%s", text(expr->token, 0));
    } else if (expr->kind == EXPR_INDEX) {
        Type owner = check_expr(gen, expr->left);
        fprintf(gen->out, "(*%s(&", is_map(owner) ? map_name(owner, "at_") : list_name(owner, "at_"));
        emit_place(gen, expr->left);
        fprintf(gen->out, ", ");
        emit_expr(gen, expr->right);
        fprintf(gen->out, "))");
    } else {
        emit_expr(gen, expr);
    }
}

static void emit_value(Gen *gen, const Expr *expr, Type wanted) {
    if (gen->had_error) return;
    Type type = check_expr(gen, expr);
    if (is_opt(wanted) && type != wanted) {
        /* a plain value or none where an optional is expected */
        if (type == TYPE_NONE) {
            fprintf(gen->out, "((%s){ 0 })", c_type(wanted));
        } else {
            fprintf(gen->out, "((%s){ true, ", c_type(wanted));
            emit_value(gen, expr, inner_of(wanted));
            fprintf(gen->out, " })");
        }
        return;
    }
    if (is_res(wanted) && type != wanted) {
        fprintf(gen->out, "((%s){ .ok = true, .value = ", c_type(wanted));
        emit_value(gen, expr, ok_of(wanted));
        fprintf(gen->out, " })");
        return;
    }
    if (type == TYPE_EMPTY_LIST || type == TYPE_EMPTY_MAP) {
        fprintf(gen->out, "((%s){ 0 })", c_type(wanted));
    } else if (is_place(expr) && needs_copy(type)) {
        fprintf(gen->out, "%s(", copy_func(type));
        emit_expr(gen, expr);
        fprintf(gen->out, ")");
    } else {
        emit_expr(gen, expr);
    }
}

static void emit_to_text(Gen *gen, const Expr *expr, Type type) {
    if (gen->had_error) return;
    if (type == TYPE_INT) {
        fprintf(gen->out, "jabu_int_str(");
    } else if (type == TYPE_BOOL) {
        fprintf(gen->out, "jabu_bool_str(");
    } else if (is_struct(type) || is_list(type) || is_map(type) || is_opt(type)) {
        fprintf(gen->out, "%s(", text_func(type));
    } else if (type == TYPE_EMPTY_LIST) {
        fprintf(gen->out, "\"[]\"");
        return;
    } else if (type == TYPE_EMPTY_MAP) {
        fprintf(gen->out, "\"{}\"");
        return;
    } else if (is_fn(type)) {
        fprintf(gen->out, "\"<%s>\"", type_name(type));
        return;
    } else {
        emit_expr(gen, expr);
        return;
    }
    emit_expr(gen, expr);
    fprintf(gen->out, ")");
}

static const char *json_name(Type type) {
    if (type == TYPE_INT) return "int";
    if (type == TYPE_BOOL) return "bool";
    if (type == TYPE_STR) return "str";
    return c_type(type);
}

/* A {value} inside HTML. What is already HTML goes as it is, and everything else is escaped. */
static void emit_html(Gen *gen, const Expr *expr) {
    Type type = check_expr(gen, expr->left);
    if (gen->had_error) return;
    const Token name = expr->name;
    if (expr->html == HTML_JSON) {
        if (type == TYPE_EMPTY_LIST || type == TYPE_EMPTY_MAP) {
            fprintf(gen->out, type == TYPE_EMPTY_LIST ? "\"[]\"" : "\"{}\"");
            return;
        }
        fprintf(gen->out, "jsontext_%s(", json_name(type));
        emit_expr(gen, expr->left);
        fprintf(gen->out, ")");
        return;
    }
    if (is_html(type)) {
        fprintf(gen->out, "(");
        emit_expr(gen, expr->left);
        fprintf(gen->out, ").m_code");
        return;
    }
    if (is_html_list(type)) {
        fprintf(gen->out, "f_std__web__join(");
        emit_expr(gen, expr->left);
        fprintf(gen->out, ").m_code");
        return;
    }
    int whole = expr->html == HTML_ATTRIBUTE || expr->html == HTML_URL;
    /* disabled={x} is there or not. aria-x and data-x are always there, as "true" or "false" */
    int spelled = name.length > 5 && (memcmp(name.start, "aria-", 5) == 0 || memcmp(name.start, "data-", 5) == 0);
    if (whole && type == TYPE_BOOL && !spelled) {
        fprintf(gen->out, "(");
        emit_expr(gen, expr->left);
        fprintf(gen->out, " ? \" %.*s\" : \"\")", name.length, name.start);
        return;
    }
    if (whole) fprintf(gen->out, "jabu_concat_n(3, \" %.*s=\\\"\", ", name.length, name.start);
    if (expr->html == HTML_URL) fprintf(gen->out, "f_std__web__escape(f_std__web__url(");
    else fprintf(gen->out, "f_std__web__escape(");
    emit_to_text(gen, expr->left, type);
    fprintf(gen->out, expr->html == HTML_URL ? "))" : ")");
    if (whole) fprintf(gen->out, ", \"\\\"\")");
}

static void emit_value(Gen *gen, const Expr *expr, Type wanted);

static void emit_value_call(Gen *gen, const Expr *expr, Type type) {
    const FnType *fn = fn_of(type);
    fprintf(gen->out, "(");
    emit_expr(gen, expr->left);
    fprintf(gen->out, ")(");
    for (int i = 0; i < expr->arg_count; i++) {
        if (i > 0) fprintf(gen->out, ", ");
        emit_value(gen, expr->args[i], i < fn->param_count ? fn->params[i] : TYPE_ERROR);
    }
    fprintf(gen->out, ")");
}

static void emit_call(Gen *gen, const Expr *expr) {
    if (gen->had_error) return;
    Token name = expr->left->token;

    if (expr->left->kind == EXPR_FIELD) {
        Type type = field_fn_type(gen, expr->left);
        if (type != TYPE_ERROR) {
            emit_value_call(gen, expr, type);
            return;
        }
    } else if (expr->left->kind != EXPR_NAME || find_local(gen, name) != NULL) {
        emit_value_call(gen, expr, check_expr(gen, expr->left));
        return;
    }

    if (expr->left->kind == EXPR_FIELD && is_map(check_expr(gen, expr->left->left))) {
        const Expr *map = expr->left->left;
        Type map_type = check_expr(gen, map);
        if (token_is(name, "has") || token_is(name, "keys") || token_is(name, "values") || token_is(name, "get")) {
            fprintf(gen->out, "%s(", map_name(map_type, token_is(name, "has") ? "has_" : token_is(name, "keys") ? "keys_" : token_is(name, "get") ? "getopt_" : "values_"));
            emit_expr(gen, map);
        } else {
            fprintf(gen->out, "%s(&", map_name(map_type, token_is(name, "remove") ? "remove_" : "clear_"));
            emit_place(gen, map);
        }
        if (expr->arg_count == 1) {
            fprintf(gen->out, ", ");
            emit_expr(gen, expr->args[0]);
        }
        fprintf(gen->out, ")");
        return;
    }

    if (expr->left->kind == EXPR_FIELD && is_list(check_expr(gen, expr->left->left))) {
        const Expr *list = expr->left->left;
        Type list_type = check_expr(gen, list);
        if (token_is(name, "join")) {
            fprintf(gen->out, "jabu_str_join_%s(", c_type(list_type));
            emit_expr(gen, list);
            fprintf(gen->out, ", ");
            emit_expr(gen, expr->args[0]);
            fprintf(gen->out, ")");
            return;
        }
        if (token_is(name, "has")) {
            fprintf(gen->out, "%s(", list_name(list_type, "has_"));
            emit_expr(gen, list);
            fprintf(gen->out, ", ");
            emit_expr(gen, expr->args[0]);
            fprintf(gen->out, ")");
            return;
        }
        fprintf(gen->out, "%s(&", list_name(list_type, token_is(name, "add") ? "add_" : token_is(name, "remove") ? "remove_" : "clear_"));
        emit_place(gen, list);
        if (expr->arg_count == 1) {
            fprintf(gen->out, ", ");
            emit_value(gen, expr->args[0], elem_of(list_type));
        }
        fprintf(gen->out, ")");
        return;
    }

    if (expr->left->kind == EXPR_FIELD) {
        Type result = check_expr(gen, expr);
        if (token_is(name, "split") || token_is(name, "chars") || token_is(name, "index_of") || token_is(name, "to_int")) {
            fprintf(gen->out, "jabu_%s_%s(", text(name, 0), c_type(result));
        } else {
            fprintf(gen->out, "jabu_str_%s(", text(name, 0));
        }
        emit_expr(gen, expr->left->left);
        for (int i = 0; i < expr->arg_count; i++) {
            fprintf(gen->out, ", ");
            emit_expr(gen, expr->args[i]);
        }
        fprintf(gen->out, ")");
        return;
    }

    if (token_is(name, "input")) {
        fprintf(gen->out, "jabu_input(");
        if (expr->arg_count == 1) {
            emit_expr(gen, expr->args[0]);
        } else {
            fprintf(gen->out, "\"\"");
        }
        fprintf(gen->out, ")");
        return;
    }

    if (token_is(name, "print")) {
        const Expr *arg = expr->args[0];
        fprintf(gen->out, "jabu_print_str(");
        emit_to_text(gen, arg, check_expr(gen, arg));
        fprintf(gen->out, ")");
        return;
    }

    const FnDecl *fn = find_fn(gen, name);
    const FnDecl *called = find_fn(gen, name);
    fprintf(gen->out, "%s%s(", called != NULL && called->is_extern ? "jabu_" : "f_", c_name(name, 0));
    for (int i = 0; i < expr->arg_count; i++) {
        if (i > 0) fprintf(gen->out, ", ");
        Type wanted = fn != NULL && i < fn->param_count ? type_from_token(gen, fn->params[i].type) : TYPE_ERROR;
        emit_value(gen, expr->args[i], wanted);
    }
    fprintf(gen->out, ")");
}

/* Writes Jabu text as a C string literal. The parser already checked the escapes. */
static void emit_c_text(FILE *out, const char *p, const char *end) {
    fputc('"', out);
    for (; p < end; p++) {
        char c = *p;
        if (c == '\n') {
            fputs("\\n", out);
        } else if (c == '\r') {
            fputs("\\r", out);
        } else if (c == '\t') {
            fputs("\\t", out);
        } else if (c == '?') {
            fputs("\\?", out); /* so "??=" is never read as a C trigraph */
        } else if (c != '\\') {
            fputc(c, out);
        } else {
            c = *++p;
            switch (c) {
                case 'n': fputs("\\n", out); break;
                case 't': fputs("\\t", out); break;
                case 'r': fputs("\\r", out); break;
                case '\\': fputs("\\\\", out); break;
                case '"': fputs("\\\"", out); break;
                case '{': fputc('{', out); break;
                case '}': fputc('}', out); break;
                case 'e': fputs("\\033", out); break;
                case 'u': {
                    unsigned long code = strtoul(p + 2, NULL, 16);
                    unsigned char bytes[4];
                    int count;
                    if (code < 0x80) {
                        bytes[0] = (unsigned char)code;
                        count = 1;
                    } else if (code < 0x800) {
                        bytes[0] = (unsigned char)(0xC0 | (code >> 6));
                        bytes[1] = (unsigned char)(0x80 | (code & 0x3F));
                        count = 2;
                    } else if (code < 0x10000) {
                        bytes[0] = (unsigned char)(0xE0 | (code >> 12));
                        bytes[1] = (unsigned char)(0x80 | ((code >> 6) & 0x3F));
                        bytes[2] = (unsigned char)(0x80 | (code & 0x3F));
                        count = 3;
                    } else {
                        bytes[0] = (unsigned char)(0xF0 | (code >> 18));
                        bytes[1] = (unsigned char)(0x80 | ((code >> 12) & 0x3F));
                        bytes[2] = (unsigned char)(0x80 | ((code >> 6) & 0x3F));
                        bytes[3] = (unsigned char)(0x80 | (code & 0x3F));
                        count = 4;
                    }
                    for (int i = 0; i < count; i++) fprintf(out, "\\%03o", bytes[i]);
                    while (p < end && *p != '}') p++;
                    break;
                }
                default: fputc(c, out); break;
            }
        }
    }
    fputc('"', out);
}

static void emit_expr(Gen *gen, const Expr *expr) {
    if (gen->had_error) return;
    switch (expr->kind) {
        case EXPR_INT:
            fprintf(gen->out, "INT64_C(%.*s)", expr->token.length, expr->token.start);
            break;
        case EXPR_STRING:
            if (expr->is_piece) {
                emit_c_text(gen->out, expr->token.start, expr->token.start + expr->token.length);
            } else {
                emit_c_text(gen->out, expr->token.start + 1, expr->token.start + expr->token.length - 1);
            }
            break;
        case EXPR_BOOL:
            fprintf(gen->out, "%.*s", expr->token.length, expr->token.start);
            break;
        case EXPR_FIELD:
            if (is_struct(check_expr(gen, expr->left))) {
                fprintf(gen->out, "(");
                emit_expr(gen, expr->left);
                fprintf(gen->out, ").m_%s", text(expr->token, 0));
            } else if (is_list(check_expr(gen, expr->left)) || is_map(check_expr(gen, expr->left))) {
                fprintf(gen->out, "(");
                emit_expr(gen, expr->left);
                fprintf(gen->out, ").length");
            } else {
                fprintf(gen->out, "jabu_str_%s(", text(expr->token, 0));
                emit_expr(gen, expr->left);
                fprintf(gen->out, ")");
            }
            break;
        case EXPR_STRUCT: {
            Type type = type_from_token(gen, expr->token);
            if (!is_struct(type)) break;
            const StructDecl *decl = struct_of(type);
            fprintf(gen->out, "((%s){ ", c_type(type));
            for (int i = 0; i < expr->arg_count; i++) {
                const Param *field = find_field(decl, expr->names[i]);
                if (i > 0) fprintf(gen->out, ", ");
                fprintf(gen->out, ".m_%s = ", text(expr->names[i], 0));
                emit_value(gen, expr->args[i], field != NULL ? type_from_token(gen, field->type) : TYPE_ERROR);
            }
            /* the fields left out take their default */
            int written = expr->arg_count;
            for (int f = 0; f < decl->field_count; f++) {
                if (decl->fields[f].value == NULL) continue;
                int given = 0;
                for (int i = 0; i < expr->arg_count; i++) {
                    if (same_name(expr->names[i], decl->fields[f].name)) given = 1;
                }
                if (given) continue;
                if (written++ > 0) fprintf(gen->out, ", ");
                fprintf(gen->out, ".m_%s = ", text(decl->fields[f].name, 0));
                emit_value(gen, decl->fields[f].value, type_from_token(gen, decl->fields[f].type));
            }
            fprintf(gen->out, " })");
            break;
        }
        case EXPR_LIST: {
            Type type = check_expr(gen, expr);
            Type elem = elem_of(type);
            for (int i = 0; i < expr->arg_count; i++) {
                fprintf(gen->out, "%s(", list_name(type, "with_"));
            }
            fprintf(gen->out, "((%s){ 0 })", c_type(type));
            for (int i = 0; i < expr->arg_count; i++) {
                fprintf(gen->out, ", ");
                emit_value(gen, expr->args[i], elem);
                fprintf(gen->out, ")");
            }
            break;
        }
        case EXPR_NONE:
            fprintf(gen->out, "0");
            break;
        case EXPR_TRY:
        case EXPR_CATCH: {
            if (expr->kind == EXPR_CATCH && expr->block == NULL) {
                Type type = check_expr(gen, expr->left);
                fprintf(gen->out, "catch_%s(", c_type(type));
                emit_expr(gen, expr->left);
                fprintf(gen->out, ", ");
                emit_value(gen, expr->right, ok_of(type));
                fprintf(gen->out, ")");
                break;
            }
            int id = -1;
            for (int i = 0; i < gen->hoisted_count; i++) {
                if (gen->hoisted[i] == expr) id = gen->hoisted_id[i];
            }
            if (id < 0) {
                error(gen, expr->token.line, "'?' can't be used here: put the value in a variable first%s%s", "", "");
                break;
            }
            fprintf(gen->out, "hoisted_%d.value", id);
            break;
        }
        case EXPR_MAP: {
            Type type = check_expr(gen, expr);
            for (int i = 0; i < expr->arg_count; i++) {
                fprintf(gen->out, "%s(", map_name(type, "with_"));
            }
            fprintf(gen->out, "((%s){ 0 })", c_type(type));
            for (int i = 0; i < expr->arg_count; i++) {
                fprintf(gen->out, ", ");
                emit_expr(gen, expr->keys[i]);
                fprintf(gen->out, ", ");
                emit_value(gen, expr->args[i], value_of(type));
                fprintf(gen->out, ")");
            }
            break;
        }
        case EXPR_INDEX:
            if (is_map(check_expr(gen, expr->left))) {
                fprintf(gen->out, "%s(", map_name(check_expr(gen, expr->left), "get_"));
                emit_expr(gen, expr->left);
                fprintf(gen->out, ", ");
                emit_expr(gen, expr->right);
                fprintf(gen->out, ")");
                break;
            }
            fprintf(gen->out, "%s(", list_name(check_expr(gen, expr->left), "get_"));
            emit_expr(gen, expr->left);
            fprintf(gen->out, ", ");
            emit_expr(gen, expr->right);
            fprintf(gen->out, ")");
            break;
        case EXPR_HTML:
            emit_html(gen, expr);
            break;
        case EXPR_INTERP:
            fprintf(gen->out, "jabu_concat_n(%d", expr->arg_count);
            for (int i = 0; i < expr->arg_count; i++) {
                const Expr *part = expr->args[i];
                fprintf(gen->out, ", ");
                emit_to_text(gen, part, check_expr(gen, part));
            }
            fprintf(gen->out, ")");
            break;
        case EXPR_NAME:
            if (find_local(gen, expr->token) == NULL && find_fn(gen, expr->token) != NULL) {
                fprintf(gen->out, "%s%s", find_fn(gen, expr->token)->is_extern ? "jabu_" : "f_", c_name(expr->token, 0));
            } else {
                fprintf(gen->out, "v_%s", text(expr->token, 0));
            }
            break;
        case EXPR_UNARY:
            fprintf(gen->out, expr->token.kind == TOKEN_MINUS ? "jabu_neg(" : "(!");
            emit_expr(gen, expr->right);
            fprintf(gen->out, ")");
            break;
        case EXPR_BINARY: {
            if (expr->token.kind == TOKEN_AND || expr->token.kind == TOKEN_OR) {
                fprintf(gen->out, "(");
                emit_expr(gen, expr->left);
                fprintf(gen->out, expr->token.kind == TOKEN_AND ? " && " : " || ");
                emit_expr(gen, expr->right);
                fprintf(gen->out, ")");
                break;
            }
            if (expr->token.kind == TOKEN_QUESTION_QUESTION) {
                Type type = check_expr(gen, expr->left);
                fprintf(gen->out, "or_%s(", c_type(type));
                emit_expr(gen, expr->left);
                fprintf(gen->out, ", ");
                emit_value(gen, expr->right, inner_of(type));
                fprintf(gen->out, ")");
                break;
            }
            if (expr->token.kind == TOKEN_EQUAL_EQUAL || expr->token.kind == TOKEN_BANG_EQUAL) {
                Type left = check_expr(gen, expr->left);
                const Expr *optional = left == TYPE_NONE ? expr->right : expr->left;
                if (left == TYPE_NONE || is_opt(left)) {
                    fprintf(gen->out, expr->token.kind == TOKEN_EQUAL_EQUAL ? "(!(" : "((");
                    emit_expr(gen, optional);
                    fprintf(gen->out, ").has)");
                    break;
                }
            }
            const char *helper = NULL;
            switch (expr->token.kind) {
                case TOKEN_PLUS: helper = check_expr(gen, expr->left) == TYPE_STR ? "jabu_concat" : "jabu_add"; break;
                case TOKEN_MINUS: helper = "jabu_sub"; break;
                case TOKEN_STAR: helper = "jabu_mul"; break;
                case TOKEN_SLASH: helper = "jabu_div"; break;
                case TOKEN_PERCENT: helper = "jabu_mod"; break;
                default: break;
            }
            if (helper != NULL) {
                fprintf(gen->out, "%s(", helper);
                emit_expr(gen, expr->left);
                fprintf(gen->out, ", ");
                emit_expr(gen, expr->right);
                fprintf(gen->out, ")");
            } else if (check_expr(gen, expr->left) == TYPE_STR) {
                fprintf(gen->out, "(strcmp(");
                emit_expr(gen, expr->left);
                fprintf(gen->out, ", ");
                emit_expr(gen, expr->right);
                fprintf(gen->out, ") %.*s 0)", expr->token.length, expr->token.start);
            } else {
                fprintf(gen->out, "(");
                emit_expr(gen, expr->left);
                fprintf(gen->out, " %.*s ", expr->token.length, expr->token.start);
                emit_expr(gen, expr->right);
                fprintf(gen->out, ")");
            }
            break;
        }
        case EXPR_CALL:
            emit_call(gen, expr);
            break;
    }
}

static void indent(Gen *gen) {
    for (int i = 0; i < gen->depth; i++) {
        fprintf(gen->out, "    ");
    }
}

static void emit_block(Gen *gen, const Block *block);

static int contains_try(const Expr *expr) {
    if (expr == NULL) return 0;
    if (expr->kind == EXPR_TRY || (expr->kind == EXPR_CATCH && expr->block != NULL)) return 1;
    if (contains_try(expr->left) || contains_try(expr->right)) return 1;
    for (int i = 0; i < expr->arg_count; i++) {
        if (contains_try(expr->args[i])) return 1;
        if (expr->kind == EXPR_MAP && contains_try(expr->keys[i])) return 1;
    }
    return 0;
}

static int leaves(const Block *block) {
    if (block->count == 0) return 0;
    StmtKind last = block->items[block->count - 1]->kind;
    return last == STMT_RETURN || last == STMT_BREAK || last == STMT_CONTINUE;
}

/* Computes every "x?" and "catch e { ... }" of an expression before the statement that uses it,
   leaving the function (or running the catch block) when there is an error or none. */
static void hoist(Gen *gen, const Expr *expr, int value_used) {
    if (expr == NULL) return;
    if (expr->kind != EXPR_CATCH || expr->block == NULL) {
        hoist(gen, expr->left, 1);
        hoist(gen, expr->right, 1);
        for (int i = 0; i < expr->arg_count; i++) {
            if (expr->kind == EXPR_MAP) hoist(gen, expr->keys[i], 1);
            hoist(gen, expr->args[i], 1);
        }
    } else {
        hoist(gen, expr->left, 1);
    }
    if (expr->kind != EXPR_TRY && (expr->kind != EXPR_CATCH || expr->block == NULL)) return;
    if (check_expr(gen, expr) == TYPE_ERROR) return;
    if (gen->hoisted_count == 64) {
        error(gen, expr->token.line, "too many '?' in one line%s%s", "", "");
        return;
    }

    Type type = check_expr(gen, expr->left);
    int id = gen->temp_count++;
    gen->hoisted[gen->hoisted_count] = expr;
    gen->hoisted_id[gen->hoisted_count++] = id;
    indent(gen);
    fprintf(gen->out, "%s hoisted_%d = ", c_type(type), id);
    emit_value(gen, expr->left, type);
    fprintf(gen->out, ";\n");

    if (expr->kind == EXPR_TRY) {
        indent(gen);
        if (is_opt(type)) {
            fprintf(gen->out, "if (!hoisted_%d.has) return ((%s){ 0 });\n", id, c_type(gen->return_type));
        } else {
            fprintf(gen->out, "if (!hoisted_%d.ok) return ((%s){ .ok = false, .error = hoisted_%d.error });\n", id,
                    c_type(gen->return_type), id);
        }
        return;
    }

    /* catch e { ... } */
    if (value_used && !leaves(expr->block)) {
        error(gen, expr->token.line, "the 'catch' block must end with return, break or continue, or give a value with 'catch value'%s%s", "", "");
    }
    indent(gen);
    fprintf(gen->out, "if (!hoisted_%d.ok) {\n", id);
    gen->depth++;
    if (expr->has_name) {
        indent(gen);
        fprintf(gen->out, "%s const v_%s = hoisted_%d.error;\n", c_type(fail_of(type)), text(expr->name, 1), id);
        declare(gen, expr->name, fail_of(type), 0);
    }
    gen->depth--;
    emit_block(gen, expr->block);
    drop_locals(gen, gen->depth + 1);
    indent(gen);
    fprintf(gen->out, "}\n");
}

/* return <p>...</p> in a function that gives an http.Response is a page with status 200. */
static void html_as_response(Gen *gen, const Stmt *stmt, Type wanted) {
    if (stmt->value == NULL || stmt->value->kind == EXPR_CATCH || !is_struct(wanted)) return;
    if (!token_is(struct_of(wanted)->name, "std.http.Response")) return;
    const Expr *value = stmt->value;
    if (value->kind == EXPR_CALL && value->left->kind == EXPR_NAME && token_is(value->left->token, "error")) return;
    if (!is_html(check_expr(gen, value))) return;
    Expr **args = keep_alloc(sizeof(Expr *) * 2);
    Expr *status = keep_alloc(sizeof(Expr));
    Expr *callee = keep_alloc(sizeof(Expr));
    Expr *call = keep_alloc(sizeof(Expr));
    if (args == NULL || status == NULL || callee == NULL || call == NULL) return;
    memset(status, 0, sizeof(Expr));
    memset(callee, 0, sizeof(Expr));
    memset(call, 0, sizeof(Expr));
    Token ok = { TOKEN_INT, "200", 3, stmt->line };
    Token page = { TOKEN_IDENT, "std.web.page", 12, stmt->line };
    status->kind = EXPR_INT;
    status->token = ok;
    callee->kind = EXPR_NAME;
    callee->token = page;
    call->kind = EXPR_CALL;
    call->token = page;
    call->left = callee;
    call->args = args;
    call->arg_count = 2;
    args[0] = status;
    args[1] = (Expr *)value;
    ((Stmt *)stmt)->value = call;
}

static void emit_stmt_inner(Gen *gen, const Stmt *stmt);

static void emit_stmt(Gen *gen, const Stmt *stmt) {
    int hoisted_base = gen->hoisted_count;
    const Expr *catch_base = gen->catch_root;
    const Expr *root = stmt->kind == STMT_LET || stmt->kind == STMT_ASSIGN || stmt->kind == STMT_EXPR ? stmt->value : NULL;
    gen->catch_root = root != NULL && root->kind == EXPR_CATCH && root->block != NULL ? root : NULL;

    /* let o: Opcoes = { ... }, o = { ... } and return { ... } know the struct they want */
    if (stmt->kind == STMT_LET && stmt->has_type) as_struct(gen, stmt->value, type_from_token(gen, stmt->type));
    if (stmt->kind == STMT_RETURN && gen->return_type != TYPE_ERROR) {
        Type wanted = is_res(gen->return_type) ? ok_of(gen->return_type) : gen->return_type;
        as_struct(gen, stmt->value, wanted);
        html_as_response(gen, stmt, wanted);
    }
    if (stmt->kind == STMT_ASSIGN && stmt->value != NULL && stmt->value->kind == EXPR_MAP) {
        if (stmt->target != NULL) {
            as_struct(gen, stmt->value, check_expr(gen, stmt->target));
        } else {
            Local *local = find_local(gen, stmt->name);
            if (local != NULL) as_struct(gen, stmt->value, local->type);
        }
    }

    switch (stmt->kind) {
        case STMT_LET:
        case STMT_ASSIGN:
        case STMT_RETURN:
        case STMT_IF:
            hoist(gen, stmt->value, !(stmt->kind == STMT_EXPR));
            break;
        case STMT_EXPR:
            hoist(gen, stmt->value, 0);
            break;
        case STMT_FOR:
            hoist(gen, stmt->from, 1);
            hoist(gen, stmt->to, 1);
            break;
        case STMT_WHILE:
            if (contains_try(stmt->value)) {
                error(gen, stmt->line, "'?' and 'catch' can't be in a while condition: compute the value before the loop%s%s", "", "");
            }
            break;
        default:
            break;
    }
    emit_stmt_inner(gen, stmt);
    gen->hoisted_count = hoisted_base;
    gen->catch_root = catch_base;
}

static void emit_stmt_inner(Gen *gen, const Stmt *stmt) {
    switch (stmt->kind) {
        case STMT_LET: {
            Type type = check_expr(gen, stmt->value);
            if (type == TYPE_VOID) {
                error(gen, stmt->line, "'%s' has no value to store%s", text(stmt->name, 0), "");
                type = TYPE_ERROR;
            }
            if (stmt->has_type) {
                Type declared = type_from_token(gen, stmt->type);
                expect_type(gen, stmt->line, declared, type);
                type = declared;
            } else if (type == TYPE_EMPTY_LIST) {
                error(gen, stmt->line, "an empty list needs a type, like 'var %s: [int] = []'", text(stmt->name, 0), "");
                type = TYPE_ERROR;
            } else if (type == TYPE_EMPTY_MAP) {
                error(gen, stmt->line, "an empty map needs a type, like 'var %s: {str: int} = {}'", text(stmt->name, 0), "");
                type = TYPE_ERROR;
            } else if (type == TYPE_NONE) {
                error(gen, stmt->line, "none needs a type, like 'var %s: int? = none'", text(stmt->name, 0), "");
                type = TYPE_ERROR;
            }
            indent(gen);
            fprintf(gen->out, "%s%s v_%s = ", c_type(type), stmt->is_var ? "" : " const", text(stmt->name, 1));
            emit_value(gen, stmt->value, type);
            fprintf(gen->out, ";\n");
            declare(gen, stmt->name, type, stmt->is_var);
            break;
        }

        case STMT_ASSIGN: {
            if (stmt->target != NULL) {
                Type target_type = check_expr(gen, stmt->target);
                Type type = check_expr(gen, stmt->value);
                Type owner = check_expr(gen, stmt->target->left);
                if (owner == TYPE_ERROR || target_type == TYPE_ERROR) {
                } else if (stmt->target->kind == EXPR_FIELD && !is_struct(owner)) {
                    error(gen, stmt->line, "'%s' cannot be changed%s", text(stmt->target->token, 0), "");
                } else if (check_changeable(gen, stmt->target, stmt->line)) {
                    expect_type(gen, stmt->line, target_type, type);
                }
                indent(gen);
                if (stmt->target->kind == EXPR_INDEX && is_map(owner)) {
                    /* m[k] = v adds the key, or changes its value */
                    fprintf(gen->out, "%s(&", map_name(owner, "set_"));
                    emit_place(gen, stmt->target->left);
                    fprintf(gen->out, ", ");
                    emit_expr(gen, stmt->target->right);
                    fprintf(gen->out, ", ");
                    emit_value(gen, stmt->value, target_type);
                    fprintf(gen->out, ");\n");
                    break;
                }
                emit_place(gen, stmt->target);
                fprintf(gen->out, " = ");
                emit_value(gen, stmt->value, target_type);
                fprintf(gen->out, ";\n");
                break;
            }

            Local *local = find_local(gen, stmt->name);
            Type type = check_expr(gen, stmt->value);
            if (local == NULL) {
                unknown_name(gen, stmt->line, stmt->name, 0);
            } else if (!local->is_var) {
                error(gen, stmt->line, "'%s' cannot change, declare it with 'var' instead of 'let'%s", text(stmt->name, 0), "");
            } else {
                expect_type(gen, stmt->line, local->type, type);
            }
            indent(gen);
            fprintf(gen->out, "v_%s = ", text(stmt->name, 1));
            emit_value(gen, stmt->value, local != NULL ? local->type : TYPE_ERROR);
            fprintf(gen->out, ";\n");
            break;
        }

        case STMT_EXPR: {
            Type type = check_expr(gen, stmt->value);
            if (is_res(type)) {
                error(gen, stmt->line, "this can fail: handle the error with '?' or 'catch'%s%s", "", "");
            }
            if (stmt->value->kind == EXPR_TRY || stmt->value->kind == EXPR_CATCH) break; /* already computed */
            indent(gen);
            emit_expr(gen, stmt->value);
            fprintf(gen->out, ";\n");
            break;
        }

        case STMT_RETURN: {
            const Expr *value = stmt->value;
            if (value != NULL && value->kind == EXPR_CALL && value->left->kind == EXPR_NAME &&
                token_is(value->left->token, "error") && find_fn(gen, value->left->token) == NULL &&
                find_local(gen, value->left->token) == NULL) {
                /* return error(...) */
                if (!is_res(gen->return_type)) {
                    error(gen, stmt->line, "this function can't fail: add '! str' to its return type to return an error%s%s", "", "");
                    break;
                }
                if (value->arg_count != 1) {
                    error(gen, stmt->line, "error(...) takes one value%s%s", "", "");
                    break;
                }
                expect_type(gen, stmt->line, fail_of(gen->return_type), check_expr(gen, value->args[0]));
                indent(gen);
                fprintf(gen->out, "return ((%s){ .ok = false, .error = ", c_type(gen->return_type));
                emit_value(gen, value->args[0], fail_of(gen->return_type));
                fprintf(gen->out, " });\n");
                break;
            }
            if (value == NULL && is_res(gen->return_type) && ok_of(gen->return_type) == TYPE_VOID) {
                indent(gen);
                fprintf(gen->out, "return ((%s){ .ok = true });\n", c_type(gen->return_type));
                break;
            }
            Type type = stmt->value != NULL ? check_expr(gen, stmt->value) : TYPE_VOID;
            if (gen->return_type == TYPE_INFER) {
                /* the first return of a function without a written type decides it */
                if (type == TYPE_NONE || type == TYPE_EMPTY_LIST || type == TYPE_EMPTY_MAP) {
                    error(gen, stmt->line, "the return type can't be guessed from %s, write it after the ')', like ': [str]'%s",
                          type == TYPE_NONE ? "none" : type == TYPE_EMPTY_LIST ? "[]" : "{}", "");
                    type = TYPE_ERROR;
                }
                gen->return_type = type;
                if (infer_current >= 0 && infer_state[infer_current] == 1 && type != TYPE_ERROR) {
                    infer_result[infer_current] = type;
                    infer_state[infer_current] = 3;
                }
            }
            if (!assignable(gen->return_type, type)) {
                error(gen, stmt->line, "this function returns %s but got %s", type_name(gen->return_type), type_name(type));
            }
            indent(gen);
            if (stmt->value != NULL) {
                fprintf(gen->out, "return ");
                emit_value(gen, stmt->value, gen->return_type);
                fprintf(gen->out, ";\n");
            } else {
                fprintf(gen->out, "return;\n");
            }
            break;
        }

        case STMT_IF: {
            if (stmt->is_let) {
                /* if let name = optional { ... } else { ... } */
                Type type = check_expr(gen, stmt->value);
                if (type != TYPE_ERROR && !is_opt(type)) {
                    error(gen, stmt->line, "'if let' needs an optional value (like int?), got %s%s", type_name(type), "");
                    break;
                }
                int id = gen->temp_count++;
                indent(gen);
                fprintf(gen->out, "{\n");
                gen->depth++;
                indent(gen);
                fprintf(gen->out, "%s const maybe_%d = ", c_type(type), id);
                emit_value(gen, stmt->value, type);
                fprintf(gen->out, ";\n");
                indent(gen);
                fprintf(gen->out, "if (maybe_%d.has) {\n", id);
                gen->depth++;
                indent(gen);
                fprintf(gen->out, "%s const v_%s = maybe_%d.value;\n", c_type(inner_of(type)), text(stmt->name, 1), id);
                declare(gen, stmt->name, inner_of(type), 0);
                gen->depth--;
                emit_block(gen, &stmt->body);
                drop_locals(gen, gen->depth + 1);
                indent(gen);
                fprintf(gen->out, "}");
                if (stmt->has_else) {
                    fprintf(gen->out, " else {\n");
                    emit_block(gen, &stmt->else_body);
                    indent(gen);
                    fprintf(gen->out, "}");
                }
                fprintf(gen->out, "\n");
                gen->depth--;
                indent(gen);
                fprintf(gen->out, "}\n");
                break;
            }
            Type type = check_expr(gen, stmt->value);
            if (type != TYPE_ERROR && type != TYPE_BOOL) {
                error(gen, stmt->line, "'if' needs a bool but got %s%s", type_name(type), "");
            }
            indent(gen);
            fprintf(gen->out, "if (");
            emit_expr(gen, stmt->value);
            fprintf(gen->out, ") {\n");
            emit_block(gen, &stmt->body);
            indent(gen);
            fprintf(gen->out, "}");
            if (stmt->has_else) {
                fprintf(gen->out, " else {\n");
                emit_block(gen, &stmt->else_body);
                indent(gen);
                fprintf(gen->out, "}");
            }
            fprintf(gen->out, "\n");
            break;
        }

        case STMT_FOR: {
            if (stmt->to == NULL && is_map(check_expr(gen, stmt->from))) {
                /* for key in map, or for key, value in map */
                Type map = check_expr(gen, stmt->from);
                int id = gen->temp_count++;
                indent(gen);
                fprintf(gen->out, "{\n");
                gen->depth++;
                indent(gen);
                fprintf(gen->out, "%s const items_%d = ", c_type(map), id);
                emit_value(gen, stmt->from, map);
                fprintf(gen->out, ";\n");
                indent(gen);
                fprintf(gen->out, "for (int64_t i_%d = 0; i_%d < items_%d.length; i_%d++) {\n", id, id, id, id);
                gen->depth++;
                indent(gen);
                fprintf(gen->out, "%s const v_%s = items_%d.keys[i_%d];\n", c_type(key_of(map)), text(stmt->name, 1), id, id);
                declare(gen, stmt->name, key_of(map), 0);
                if (stmt->has_second) {
                    indent(gen);
                    fprintf(gen->out, "%s const v_%s = items_%d.values[i_%d];\n", c_type(value_of(map)), text(stmt->second, 1), id, id);
                    declare(gen, stmt->second, value_of(map), 0);
                }
                gen->depth--;
                gen->loop_depth++;
                emit_block(gen, &stmt->body);
                gen->loop_depth--;
                drop_locals(gen, gen->depth + 1);
                indent(gen);
                fprintf(gen->out, "}\n");
                gen->depth--;
                indent(gen);
                fprintf(gen->out, "}\n");
                break;
            }
            if (stmt->to == NULL) {
                Type list = check_expr(gen, stmt->from);
                if (list != TYPE_ERROR && !is_list(list)) {
                    error(gen, stmt->line, "'for ... in' needs a list, a map or a range like '1 to 10', got %s%s", type_name(list), "");
                    list = TYPE_ERROR;
                }
                Type elem = is_list(list) ? elem_of(list) : TYPE_ERROR;
                int id = gen->temp_count++;
                indent(gen);
                fprintf(gen->out, "{\n");
                gen->depth++;
                indent(gen);
                fprintf(gen->out, "%s const items_%d = ", c_type(list), id);
                emit_value(gen, stmt->from, list);
                fprintf(gen->out, ";\n");
                indent(gen);
                fprintf(gen->out, "for (int64_t i_%d = 0; i_%d < items_%d.length; i_%d++) {\n", id, id, id, id);
                gen->depth++;
                indent(gen);
                if (stmt->has_second) {
                    /* for i, item in list */
                    fprintf(gen->out, "int64_t const v_%s = i_%d;\n", text(stmt->name, 1), id);
                    declare(gen, stmt->name, TYPE_INT, 0);
                    indent(gen);
                    fprintf(gen->out, "%s const v_%s = items_%d.items[i_%d];\n", c_type(elem), text(stmt->second, 1), id, id);
                    declare(gen, stmt->second, elem, 0);
                } else {
                    fprintf(gen->out, "%s const v_%s = items_%d.items[i_%d];\n", c_type(elem), text(stmt->name, 1), id, id);
                    declare(gen, stmt->name, elem, 0);
                }
                gen->depth--;
                gen->loop_depth++;
                emit_block(gen, &stmt->body);
                gen->loop_depth--;
                drop_locals(gen, gen->depth + 1);
                indent(gen);
                fprintf(gen->out, "}\n");
                gen->depth--;
                indent(gen);
                fprintf(gen->out, "}\n");
                break;
            }

            if (stmt->has_second) {
                error(gen, stmt->line, "'for' with a range takes one name, like 'for i in 1 to 10'%s%s", "", "");
            }
            Type from = check_expr(gen, stmt->from);
            Type to = check_expr(gen, stmt->to);
            if ((from != TYPE_ERROR && from != TYPE_INT) || (to != TYPE_ERROR && to != TYPE_INT)) {
                error(gen, stmt->line, "'for' needs numbers%s%s", "", "");
            }
            int id = gen->temp_count++;
            indent(gen);
            fprintf(gen->out, "for (int64_t v_%s = ", text(stmt->name, 1));
            emit_expr(gen, stmt->from);
            fprintf(gen->out, ", end_%d = ", id);
            emit_expr(gen, stmt->to);
            fprintf(gen->out, "; v_%s <= end_%d; v_%s++) {\n", text(stmt->name, 1), id, text(stmt->name, 1));
            begin_scope(gen);
            declare(gen, stmt->name, TYPE_INT, 0);
            gen->depth--;
            gen->loop_depth++;
            emit_block(gen, &stmt->body);
            gen->loop_depth--;
            gen->depth++;
            end_scope(gen);
            indent(gen);
            fprintf(gen->out, "}\n");
            break;
        }

        case STMT_WHILE: {
            Type type = check_expr(gen, stmt->value);
            if (type != TYPE_ERROR && type != TYPE_BOOL) {
                error(gen, stmt->line, "'while' needs a bool but got %s%s", type_name(type), "");
            }
            indent(gen);
            fprintf(gen->out, "while (");
            emit_expr(gen, stmt->value);
            fprintf(gen->out, ") {\n");
            gen->loop_depth++;
            emit_block(gen, &stmt->body);
            gen->loop_depth--;
            indent(gen);
            fprintf(gen->out, "}\n");
            break;
        }

        case STMT_BREAK:
        case STMT_CONTINUE: {
            const char *word = stmt->kind == STMT_BREAK ? "break" : "continue";
            if (gen->loop_depth == 0) {
                error(gen, stmt->line, "'%s' can only be used inside a loop%s", word, "");
            }
            indent(gen);
            fprintf(gen->out, "%s;\n", word);
            break;
        }
    }
}

static void emit_block(Gen *gen, const Block *block) {
    begin_scope(gen);
    for (int i = 0; i < block->count; i++) {
        emit_stmt(gen, block->items[i]);
    }
    end_scope(gen);
}

static void emit_signature(Gen *gen, const FnDecl *fn) {
    Type ret = fn_result(gen, fn);
    fprintf(gen->out, "static %s f_%s(", c_type(ret), c_name(fn->name, 0));
    if (fn->param_count == 0) {
        fprintf(gen->out, "void");
    }
    for (int i = 0; i < fn->param_count; i++) {
        if (i > 0) fprintf(gen->out, ", ");
        Type type = type_from_token(gen, fn->params[i].type);
        fprintf(gen->out, "%s v_%s", c_type(type), text(fn->params[i].name, 0));
    }
    fprintf(gen->out, ")");
}

static const char *runtime[] = {
    "#define JABU_RUNTIME 1\n",
    "#ifndef _WIN32\n",
    "#define _POSIX_C_SOURCE 200809L\n",
    "#define _DEFAULT_SOURCE\n",
    "#endif\n",
    "#if defined(__GNUC__) || defined(__clang__)\n",
    "#pragma GCC diagnostic ignored \"-Wunused-function\"\n",
    "#pragma GCC diagnostic ignored \"-Wunused-parameter\"\n",
    "#pragma GCC diagnostic ignored \"-Wunused-variable\"\n",
    "#endif\n",
    "#ifdef _WIN32\n",
    "int SetConsoleOutputCP(unsigned int code_page);\n",
    "int SetConsoleCP(unsigned int code_page);\n",
    "#endif\n",
    "#include <stdarg.h>\n",
    "#include <stdbool.h>\n",
    "#include <stdint.h>\n",
    "#include <stdio.h>\n",
    "#include <stdlib.h>\n",
    "#ifdef _WIN32\n",
    "/* msvcrt.dll, which tcc links against on Windows, does not export the\n",
    "   C99 strtoll/strtoull. Use the MS names, like mingw does. */\n",
    "#ifndef strtoll\n",
    "#define strtoll _strtoi64\n",
    "#endif\n",
    "#ifndef strtoull\n",
    "#define strtoull _strtoui64\n",
    "#endif\n",
    "#endif\n",
    "#include <string.h>\n",
    "\n",
    "static inline void jabu_panic(const char *message) {\n",
    "    fflush(stdout);\n",
    "    fprintf(stderr, \"panic: %s\\n\", message);\n",
    "    exit(101);\n",
    "}\n",
    "static inline void jabu_overflow(void) { jabu_panic(\"number too big (overflow)\"); }\n",
    "static inline int64_t jabu_add(int64_t a, int64_t b) {\n",
    "    if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b)) jabu_overflow();\n",
    "    return a + b;\n",
    "}\n",
    "static inline int64_t jabu_sub(int64_t a, int64_t b) {\n",
    "    if ((b < 0 && a > INT64_MAX + b) || (b > 0 && a < INT64_MIN + b)) jabu_overflow();\n",
    "    return a - b;\n",
    "}\n",
    "static inline int64_t jabu_mul(int64_t a, int64_t b) {\n",
    "    if (a == 0 || b == 0) return 0;\n",
    "    if (a > 0) {\n",
    "        if (b > 0 ? a > INT64_MAX / b : b < INT64_MIN / a) jabu_overflow();\n",
    "    } else {\n",
    "        if (b > 0 ? a < INT64_MIN / b : b < INT64_MAX / a) jabu_overflow();\n",
    "    }\n",
    "    return a * b;\n",
    "}\n",
    "static inline int64_t jabu_mod(int64_t a, int64_t b) { if (b == 0) jabu_panic(\"division by zero\"); if (b == -1) return 0; return a % b; }\n",
    "static inline int64_t jabu_div(int64_t a, int64_t b) { if (b == 0) jabu_panic(\"division by zero\"); if (a == INT64_MIN && b == -1) jabu_panic(\"number too big (overflow)\"); return a / b; }\n",
    "static inline void jabu_check_index(int64_t i, int64_t length) {\n"
    "    if (i < 0 || i >= length) {\n"
    "        char message[96];\n"
    "        snprintf(message, sizeof(message), \"index %lld is outside the list (length %lld)\", (long long)i, (long long)length);\n"
    "        jabu_panic(message);\n"
    "    }\n"
    "}\n",
    "static inline int64_t jabu_neg(int64_t a) { if (a == INT64_MIN) jabu_panic(\"number too big (overflow)\"); return -a; }\n",
    "static inline void jabu_write_int(int64_t v) { printf(\"%lld\", (long long)v); }\n",
    "static inline void jabu_write_bool(bool v) { fputs(v ? \"true\" : \"false\", stdout); }\n",
    "static inline void jabu_write_str(const char *v) { fputs(v, stdout); }\n",
    "static inline void jabu_print_int(int64_t v) { jabu_write_int(v); putchar('\\n'); }\n",
    "static inline void jabu_print_bool(bool v) { jabu_write_bool(v); putchar('\\n'); }\n",
    "static inline void jabu_print_str(const char *v) { jabu_write_str(v); putchar('\\n'); }\n",
    "@gc\n",
    "static inline char *jabu_alloc(size_t size) { return jabu_gc_alloc(size); }\n",
    "static inline const char *jabu_concat_n(int count, ...) {\n",
    "    va_list args, again;\n",
    "    va_start(args, count);\n",
    "    va_copy(again, args);\n",
    "    size_t total = 0;\n",
    "    for (int i = 0; i < count; i++) total += strlen(va_arg(args, const char *));\n",
    "    va_end(args);\n",
    "    char *result = jabu_alloc(total + 1);\n",
    "    char *p = result;\n",
    "    for (int i = 0; i < count; i++) { const char *s = va_arg(again, const char *); size_t n = strlen(s); memcpy(p, s, n); p += n; }\n",
    "    va_end(again);\n",
    "    *p = '\\0';\n",
    "    return result;\n",
    "}\n",
    "static inline const char *jabu_concat(const char *a, const char *b) { return jabu_concat_n(2, a, b); }\n",
    "static inline uint64_t jabu_hash_str(const char *s) { uint64_t h = 1469598103934665603ULL; while (*s) { h ^= (unsigned char)*s++; h *= 1099511628211ULL; } return h; }\n",
    "static inline uint64_t jabu_hash_int(int64_t v) { uint64_t x = (uint64_t)v; x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33; return x; }\n",
    "static inline const char *jabu_int_str(int64_t v) { char *s = jabu_alloc(24); snprintf(s, 24, \"%lld\", (long long)v); return s; }\n",
    "static inline const char *jabu_bool_str(bool v) { return v ? \"true\" : \"false\"; }\n",
    "static inline const char *jabu_input(const char *prompt) {\n",
    "    fputs(prompt, stdout);\n",
    "    fflush(stdout);\n",
    "    size_t size = 64, length = 0;\n",
    "    char *line = jabu_alloc(size);\n",
    "    int c;\n",
    "    while ((c = getchar()) != EOF && c != '\\n') {\n",
    "        if (length + 1 >= size) { size *= 2; line = jabu_gc_realloc(line, size); }\n",
    "        line[length++] = (char)c;\n",
    "    }\n",
    "    if (length > 0 && line[length - 1] == '\\r') length--;\n",
    "    line[length] = '\\0';\n",
    "    return line;\n",
    "}\n",
    "static inline int64_t jabu_str_length(const char *s) { int64_t n = 0; for (; *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++; return n; }\n",
    "static inline int64_t jabu_str_bytes(const char *s) { return (int64_t)strlen(s); }\n",
    "static inline bool jabu_str_has(const char *s, const char *part) { return strstr(s, part) != NULL; }\n",
    "static inline const char *jabu_str_case(const char *s, bool upper) {\n",
    "    size_t n = strlen(s);\n",
    "    char *r = jabu_alloc(n + 1);\n",
    "    for (size_t i = 0; i <= n; i++) {\n",
    "        unsigned char c = (unsigned char)s[i];\n",
    "        if (upper && c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);\n",
    "        else if (!upper && c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);\n",
    "        else if (i > 0 && (unsigned char)s[i - 1] == 0xC3) {\n",
    "            if (upper && c >= 0xA0 && c <= 0xBE && c != 0xB7) c = (unsigned char)(c - 0x20);\n",
    "            else if (!upper && c >= 0x80 && c <= 0x9E && c != 0x97) c = (unsigned char)(c + 0x20);\n",
    "        }\n",
    "        r[i] = (char)c;\n",
    "    }\n",
    "    return r;\n",
    "}\n",
    "static inline const char *jabu_str_upper(const char *s) { return jabu_str_case(s, true); }\n",
    "static inline const char *jabu_str_lower(const char *s) { return jabu_str_case(s, false); }\n",
    "static inline const char *jabu_str_trim(const char *s) {\n",
    "    while (*s == ' ' || *s == '\\t' || *s == '\\n' || *s == '\\r') s++;\n",
    "    size_t n = strlen(s);\n",
    "    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\\t' || s[n - 1] == '\\n' || s[n - 1] == '\\r')) n--;\n",
    "    char *r = jabu_alloc(n + 1);\n",
    "    memcpy(r, s, n);\n",
    "    r[n] = '\\0';\n",
    "    return r;\n",
    "}\n",
    "\n",
    NULL
};

static int check_structs(Gen *gen) {
    const Program *program = gen->program;
    int ok = 1;

    for (int i = 0; i < program->struct_count; i++) {
        const StructDecl *decl = &program->structs[i];
        Token name = decl->name;
        gen->path = decl->path;
        if (info_out != NULL) {
            char what[200];
            Token short_name = last_part(name);
            int used = snprintf(what, sizeof(what), "struct %.*s { ", short_name.length, short_name.start);
            for (int f = 0; f < decl->field_count && used < (int)sizeof(what); f++) {
                used += snprintf(what + used, sizeof(what) - (size_t)used, "%s%.*s: %.*s", f ? ", " : "",
                                 decl->fields[f].name.length, decl->fields[f].name.start,
                                 decl->fields[f].type.length, decl->fields[f].type.start);
            }
            if (used < (int)sizeof(what)) snprintf(what + used, sizeof(what) - (size_t)used, " }");
            info(name, what);
            for (int f = 0; f < decl->field_count; f++) {
                char field[200];
                snprintf(field, sizeof(field), "%.*s: %.*s", decl->fields[f].name.length, decl->fields[f].name.start,
                         decl->fields[f].type.length, decl->fields[f].type.start);
                info(decl->fields[f].name, field);
            }
        }

        int last = 0;
        for (int c = 0; c < name.length; c++) {
            if (name.start[c] == '.') last = c + 1;
        }
        char first = name.start[last];
        if (first < 'A' || first > 'Z') {
            error(gen, name.line, "struct names start with an uppercase letter: '%s'%s", text(name, 0), "");
            ok = 0;
        }
        for (int j = 0; j < i; j++) {
            if (same_name(program->structs[j].name, name)) {
                error(gen, name.line, "struct '%s' is defined twice%s", text(name, 0), "");
                ok = 0;
            }
        }
        for (int f = 0; f < decl->field_count; f++) {
            Type wanted = type_from_token(gen, decl->fields[f].type);
            if (wanted == TYPE_ERROR) ok = 0;
            const Expr *value = decl->fields[f].value;
            if (value != NULL && wanted != TYPE_ERROR) {
                Type given = check_expr(gen, value);
                if (given != TYPE_ERROR && !assignable(wanted, given)) {
                    char what[160];
                    snprintf(what, sizeof(what), "the default of '%.60s' should be %.60s", text(decl->fields[f].name, 0),
                             type_name(wanted));
                    error(gen, decl->fields[f].name.line, "%s but got %s", what, type_name(given));
                    ok = 0;
                } else if (given == TYPE_ERROR) {
                    ok = 0;
                }
            }
            for (int g = 0; g < f; g++) {
                if (same_name(decl->fields[g].name, decl->fields[f].name)) {
                    error(gen, decl->fields[f].name.line, "field '%s' is defined twice%s", text(decl->fields[f].name, 0), "");
                    ok = 0;
                }
            }
        }
    }
    return ok;
}

static int emit_struct(Gen *gen, int index, int *state);

/* optN and resN hold their values directly, so the structs inside them come first. */
static char opt_done[MAX_OPT_TYPES];
static char res_done[MAX_RES_TYPES];

static int emit_wrapper(Gen *gen, Type type, int *state) {
    if (is_struct(type)) return emit_struct(gen, type - TYPE_STRUCT, state);
    if (is_opt(type)) {
        if (opt_done[type - TYPE_OPT]) return 1;
        if (!emit_wrapper(gen, inner_of(type), state)) return 0;
        opt_done[type - TYPE_OPT] = 1;
        fprintf(gen->out, "struct %s {\n    bool has;\n", c_type(type));
        fprintf(gen->out, "    %s value;\n};\n\n", c_type(inner_of(type)));
        return 1;
    }
    if (is_res(type)) {
        if (res_done[type - TYPE_RES]) return 1;
        if (!emit_wrapper(gen, ok_of(type), state) || !emit_wrapper(gen, fail_of(type), state)) return 0;
        res_done[type - TYPE_RES] = 1;
        fprintf(gen->out, "struct %s {\n    bool ok;\n", c_type(type));
        if (ok_of(type) != TYPE_VOID) fprintf(gen->out, "    %s value;\n", c_type(ok_of(type)));
        fprintf(gen->out, "    %s error;\n};\n\n", c_type(fail_of(type)));
        return 1;
    }
    return 1;
}

static int emit_struct(Gen *gen, int index, int *state) {
    if (state[index] == 2) return 1;
    const StructDecl *decl = &gen->program->structs[index];
    gen->path = decl->path;
    if (state[index] == 1) {
        error(gen, decl->name.line, "struct '%s' contains itself%s", text(decl->name, 0), "");
        return 0;
    }
    state[index] = 1;

    for (int f = 0; f < decl->field_count; f++) {
        Type type = type_from_token(gen, decl->fields[f].type);
        if ((is_struct(type) || is_opt(type) || is_res(type)) && !emit_wrapper(gen, type, state)) return 0;
    }

    fprintf(gen->out, "struct s_%s {\n", c_name(decl->name, 0));
    if (decl->field_count == 0) {
        fprintf(gen->out, "    char empty;\n");
    }
    for (int f = 0; f < decl->field_count; f++) {
        Type type = type_from_token(gen, decl->fields[f].type);
        fprintf(gen->out, "    %s m_%s;\n", c_type(type), text(decl->fields[f].name, 0));
    }
    fprintf(gen->out, "};\n\n");
    state[index] = 2;
    return 1;
}

static void write_text_of(Gen *gen, Type type, const char *value) {
    if (type == TYPE_INT) {
        fprintf(gen->out, "jabu_int_str(%s)", value);
    } else if (type == TYPE_BOOL) {
        fprintf(gen->out, "jabu_bool_str(%s)", value);
    } else if (type == TYPE_STR) {
        fprintf(gen->out, "jabu_concat_n(3, \"\\\"\", %s, \"\\\"\")", value);
    } else if (is_fn(type)) {
        fprintf(gen->out, "\"<%s>\"", type_name(type));
    } else if (is_res(type)) {
        fprintf(gen->out, "\"<%s>\"", type_name(type));
    } else {
        fprintf(gen->out, "%s(%s)", text_func(type), value);
    }
}

static void write_copy_of(Gen *gen, Type type, const char *value) {
    if (needs_copy(type)) {
        fprintf(gen->out, "%s(%s)", copy_func(type), value);
    } else {
        fprintf(gen->out, "%s", value);
    }
}

static void emit_struct_to_text(Gen *gen, const StructDecl *decl) {
    char name[128];
    snprintf(name, sizeof(name), "%.100s", text(decl->name, 0));
    const char *c = c_name(decl->name, 0);
    fprintf(gen->out, "static const char *str_%s(s_%s v) {\n", c, c);
    if (decl->field_count == 0) {
        fprintf(gen->out, "    (void)v;\n    return \"%s {}\";\n}\n\n", name);
        return;
    }
    fprintf(gen->out, "    return jabu_concat_n(%d, \"%s { %s: \"", decl->field_count * 2 + 1, name, text(decl->fields[0].name, 1));
    for (int f = 0; f < decl->field_count; f++) {
        Type type = type_from_token(gen, decl->fields[f].type);
        char value[160];
        snprintf(value, sizeof(value), "v.m_%.100s", text(decl->fields[f].name, 1));
        fprintf(gen->out, ", ");
        write_text_of(gen, type, value);
        if (f + 1 < decl->field_count) {
            fprintf(gen->out, ", \", %s: \"", text(decl->fields[f + 1].name, 0));
        } else {
            fprintf(gen->out, ", \" }\"");
        }
    }
    fprintf(gen->out, ");\n}\n\n");
}

static void emit_struct_copy(Gen *gen, int index) {
    Type type = TYPE_STRUCT + index;
    if (!needs_copy(type)) return;
    const StructDecl *decl = struct_of(type);
    char name[160];
    snprintf(name, sizeof(name), "%s", c_type(type));
    fprintf(gen->out, "static %s %s(%s v) {\n    %s r = v;\n", name, copy_func(type), name, name);
    for (int f = 0; f < decl->field_count; f++) {
        Type field = type_from_token(gen, decl->fields[f].type);
        if (!needs_copy(field)) continue;
        char value[160];
        snprintf(value, sizeof(value), "v.m_%.100s", text(decl->fields[f].name, 1));
        fprintf(gen->out, "    r.m_%s = ", text(decl->fields[f].name, 1));
        write_copy_of(gen, field, value);
        fprintf(gen->out, ";\n");
    }
    fprintf(gen->out, "    return r;\n}\n\n");
}

static int list_has_equality(Type list) {
    Type elem = elem_of(list);
    return elem == TYPE_INT || elem == TYPE_BOOL || elem == TYPE_STR;
}

static void emit_list_prototypes(Gen *gen, Type list) {
    char l[64];
    char e[160];
    snprintf(l, sizeof(l), "%s", c_type(list));
    snprintf(e, sizeof(e), "%s", c_type(elem_of(list)));
    FILE *out = gen->out;
    fprintf(out, "static void %s(%s *list, %s value);\n", list_name(list, "add_"), l, e);
    fprintf(out, "static %s *%s(%s *list, int64_t i);\n", e, list_name(list, "at_"), l);
    fprintf(out, "static %s %s(%s list, int64_t i);\n", e, list_name(list, "get_"), l);
    fprintf(out, "static %s %s(%s *list, int64_t i);\n", e, list_name(list, "remove_"), l);
    fprintf(out, "static void %s(%s *list);\n", list_name(list, "clear_"), l);
    fprintf(out, "static %s %s(%s list, %s value);\n", l, list_name(list, "with_"), l, e);
    fprintf(out, "static %s %s(%s list);\n", l, list_name(list, "copy_"), l);
    fprintf(out, "static const char *%s(%s list);\n", list_name(list, "str_"), l);
    if (list_has_equality(list)) {
        fprintf(out, "static bool %s(%s list, %s value);\n", list_name(list, "has_"), l, e);
    }
}

static void emit_list_functions(Gen *gen, Type list) {
    Type elem = elem_of(list);
    char l[64];
    char e[160];
    snprintf(l, sizeof(l), "%s", c_type(list));
    snprintf(e, sizeof(e), "%s", c_type(elem));
    FILE *out = gen->out;

    fprintf(out, "static void %s(%s *list, %s value) {\n", list_name(list, "add_"), l, e);
    fprintf(out, "    if (list->length == list->capacity) {\n");
    fprintf(out, "        int64_t capacity = list->capacity == 0 ? 4 : list->capacity * 2;\n");
    fprintf(out, "        %s *items = jabu_gc_realloc(list->items, (size_t)capacity * sizeof(%s));\n", e, e);
    fprintf(out, "        list->items = items;\n        list->capacity = capacity;\n    }\n");
    fprintf(out, "    list->items[list->length++] = value;\n}\n\n");

    fprintf(out, "static %s *%s(%s *list, int64_t i) {\n", e, list_name(list, "at_"), l);
    fprintf(out, "    jabu_check_index(i, list->length);\n    return &list->items[i];\n}\n\n");

    fprintf(out, "static %s %s(%s list, int64_t i) {\n", e, list_name(list, "get_"), l);
    fprintf(out, "    jabu_check_index(i, list.length);\n    return list.items[i];\n}\n\n");

    fprintf(out, "static %s %s(%s *list, int64_t i) {\n", e, list_name(list, "remove_"), l);
    fprintf(out, "    jabu_check_index(i, list->length);\n    %s value = list->items[i];\n", e);
    fprintf(out, "    memmove(&list->items[i], &list->items[i + 1], (size_t)(list->length - i - 1) * sizeof(%s));\n", e);
    fprintf(out, "    list->length--;\n    return value;\n}\n\n");

    fprintf(out, "static void %s(%s *list) {\n    list->length = 0;\n}\n\n", list_name(list, "clear_"), l);

    fprintf(out, "static %s %s(%s list, %s value) {\n", l, list_name(list, "with_"), l, e);
    fprintf(out, "    %s(&list, value);\n    return list;\n}\n\n", list_name(list, "add_"));

    fprintf(out, "static %s %s(%s list) {\n", l, list_name(list, "copy_"), l);
    fprintf(out, "    %s result = { 0 };\n", l);
    fprintf(out, "    for (int64_t i = 0; i < list.length; i++) %s(&result, ", list_name(list, "add_"));
    write_copy_of(gen, elem, "list.items[i]");
    fprintf(out, ");\n    return result;\n}\n\n");

    fprintf(out, "static const char *%s(%s list) {\n", list_name(list, "str_"), l);
    fprintf(out, "    const char *text = \"[\";\n");
    fprintf(out, "    for (int64_t i = 0; i < list.length; i++) text = jabu_concat_n(3, text, i == 0 ? \"\" : \", \", ");
    write_text_of(gen, elem, "list.items[i]");
    fprintf(out, ");\n    return jabu_concat(text, \"]\");\n}\n\n");

    if (list_has_equality(list)) {
        fprintf(out, "static bool %s(%s list, %s value) {\n", list_name(list, "has_"), l, e);
        fprintf(out, "    for (int64_t i = 0; i < list.length; i++) {\n");
        if (elem == TYPE_STR) {
            fprintf(out, "        if (strcmp(list.items[i], value) == 0) return true;\n");
        } else {
            fprintf(out, "        if (list.items[i] == value) return true;\n");
        }
        fprintf(out, "    }\n    return false;\n}\n\n");
    }
}

static void emit_map_prototypes(Gen *gen, Type map) {
    char m[64], k[160], v[160], kl[64], vl[64];
    snprintf(m, sizeof(m), "%s", c_type(map));
    snprintf(k, sizeof(k), "%s", c_type(key_of(map)));
    snprintf(v, sizeof(v), "%s", c_type(value_of(map)));
    snprintf(kl, sizeof(kl), "%s", c_type(list_of(key_of(map))));
    snprintf(vl, sizeof(vl), "%s", c_type(list_of(value_of(map))));
    FILE *out = gen->out;
    fprintf(out, "static int64_t find_%s(%s map, %s key);\n", m, m, k);
    fprintf(out, "static void set_%s(%s *map, %s key, %s value);\n", m, m, k, v);
    fprintf(out, "static %s *at_%s(%s *map, %s key);\n", v, m, m, k);
    fprintf(out, "static %s get_%s(%s map, %s key);\n", v, m, m, k);
    fprintf(out, "static bool has_%s(%s map, %s key);\n", m, m, k);
    fprintf(out, "static void remove_%s(%s *map, %s key);\n", m, m, k);
    fprintf(out, "static void clear_%s(%s *map);\n", m, m);
    fprintf(out, "static %s with_%s(%s map, %s key, %s value);\n", m, m, m, k, v);
    fprintf(out, "static %s copy_%s(%s map);\n", m, m, m);
    fprintf(out, "static const char *str_%s(%s map);\n", m, m);
    fprintf(out, "static %s keys_%s(%s map);\n", kl, m, m);
    fprintf(out, "static %s values_%s(%s map);\n", vl, m, m);
    Type maybe = find_opt(value_of(map));
    if (maybe != TYPE_ERROR) fprintf(out, "static %s getopt_%s(%s map, %s key);\n", c_type(maybe), m, m, k);
}

/* A map keeps its keys and values in the order they were added, and an index of
   slots (open addressing) to find a key fast. A slot holds the position + 1, or 0 if empty. */
static void emit_map_functions(Gen *gen, Type map) {
    Type key = key_of(map);
    Type value = value_of(map);
    char m[64], k[160], v[160], kl[64], vl[64];
    snprintf(m, sizeof(m), "%s", c_type(map));
    snprintf(k, sizeof(k), "%s", c_type(key));
    snprintf(v, sizeof(v), "%s", c_type(value));
    snprintf(kl, sizeof(kl), "%s", c_type(list_of(key)));
    snprintf(vl, sizeof(vl), "%s", c_type(list_of(value)));
    const char *hash = key == TYPE_STR ? "jabu_hash_str" : "jabu_hash_int";
    FILE *out = gen->out;

    fprintf(out, "static int64_t find_%s(%s map, %s key) {\n", m, m, k);
    fprintf(out, "    if (map.slot_count == 0) return -1;\n");
    fprintf(out, "    uint64_t mask = (uint64_t)map.slot_count - 1;\n");
    fprintf(out, "    for (uint64_t i = %s(key) & mask;; i = (i + 1) & mask) {\n", hash);
    fprintf(out, "        int64_t slot = map.slots[i];\n        if (slot == 0) return -1;\n");
    if (key == TYPE_STR) {
        fprintf(out, "        if (strcmp(map.keys[slot - 1], key) == 0) return slot - 1;\n");
    } else {
        fprintf(out, "        if (map.keys[slot - 1] == key) return slot - 1;\n");
    }
    fprintf(out, "    }\n}\n\n");

    fprintf(out, "static void index_%s(%s *map, int64_t position) {\n", m, m);
    fprintf(out, "    uint64_t mask = (uint64_t)map->slot_count - 1;\n");
    fprintf(out, "    uint64_t i = %s(map->keys[position]) & mask;\n", hash);
    fprintf(out, "    while (map->slots[i] != 0) i = (i + 1) & mask;\n");
    fprintf(out, "    map->slots[i] = position + 1;\n}\n\n");

    fprintf(out, "static void reindex_%s(%s *map, int64_t slot_count) {\n", m, m);
    fprintf(out, "    int64_t *slots = jabu_gc_alloc((size_t)slot_count * sizeof(int64_t));\n");
    fprintf(out, "    map->slots = slots;\n    map->slot_count = slot_count;\n");
    fprintf(out, "    for (int64_t p = 0; p < map->length; p++) index_%s(map, p);\n}\n\n", m);

    fprintf(out, "static void set_%s(%s *map, %s key, %s value) {\n", m, m, k, v);
    fprintf(out, "    int64_t found = find_%s(*map, key);\n", m);
    fprintf(out, "    if (found >= 0) {\n        map->values[found] = value;\n        return;\n    }\n");
    fprintf(out, "    if (map->length == map->capacity) {\n");
    fprintf(out, "        int64_t capacity = map->capacity == 0 ? 4 : map->capacity * 2;\n");
    fprintf(out, "        %s *keys = jabu_gc_realloc(map->keys, (size_t)capacity * sizeof(%s));\n", k, k);
    fprintf(out, "        map->keys = keys;\n");
    fprintf(out, "        %s *values = jabu_gc_realloc(map->values, (size_t)capacity * sizeof(%s));\n", v, v);
    fprintf(out, "        map->values = values;\n");
    fprintf(out, "        map->capacity = capacity;\n    }\n");
    fprintf(out, "    map->keys[map->length] = key;\n    map->values[map->length] = value;\n    map->length++;\n");
    fprintf(out, "    if (map->length * 2 > map->slot_count) {\n");
    fprintf(out, "        reindex_%s(map, map->slot_count == 0 ? 8 : map->slot_count * 2);\n", m);
    fprintf(out, "    } else {\n        index_%s(map, map->length - 1);\n    }\n}\n\n", m);

    /* The message for a missing key shows the key. */
    const char *key_text = key == TYPE_STR ? "jabu_concat_n(3, \"\\\"\", key, \"\\\"\")" : "jabu_int_str(key)";
    fprintf(out, "static %s *at_%s(%s *map, %s key) {\n", v, m, m, k);
    fprintf(out, "    int64_t found = find_%s(*map, key);\n", m);
    fprintf(out, "    if (found < 0) jabu_panic(jabu_concat_n(3, \"key \", %s, \" is not in the map\"));\n", key_text);
    fprintf(out, "    return &map->values[found];\n}\n\n");

    fprintf(out, "static %s get_%s(%s map, %s key) {\n    return *at_%s(&map, key);\n}\n\n", v, m, m, k, m);

    fprintf(out, "static bool has_%s(%s map, %s key) {\n    return find_%s(map, key) >= 0;\n}\n\n", m, m, k, m);

    fprintf(out, "static void remove_%s(%s *map, %s key) {\n", m, m, k);
    fprintf(out, "    int64_t found = find_%s(*map, key);\n    if (found < 0) return;\n", m);
    fprintf(out, "    memmove(&map->keys[found], &map->keys[found + 1], (size_t)(map->length - found - 1) * sizeof(%s));\n", k);
    fprintf(out, "    memmove(&map->values[found], &map->values[found + 1], (size_t)(map->length - found - 1) * sizeof(%s));\n", v);
    fprintf(out, "    map->length--;\n    reindex_%s(map, map->slot_count);\n}\n\n", m);

    fprintf(out, "static void clear_%s(%s *map) {\n", m, m);
    fprintf(out, "    map->length = 0;\n");
    fprintf(out, "    if (map->slot_count > 0) memset(map->slots, 0, (size_t)map->slot_count * sizeof(int64_t));\n}\n\n");

    fprintf(out, "static %s with_%s(%s map, %s key, %s value) {\n", m, m, m, k, v);
    fprintf(out, "    set_%s(&map, key, value);\n    return map;\n}\n\n", m);

    fprintf(out, "static %s copy_%s(%s map) {\n", m, m, m);
    fprintf(out, "    %s result = { 0 };\n", m);
    fprintf(out, "    for (int64_t i = 0; i < map.length; i++) set_%s(&result, map.keys[i], ", m);
    write_copy_of(gen, value, "map.values[i]");
    fprintf(out, ");\n    return result;\n}\n\n");

    fprintf(out, "static const char *str_%s(%s map) {\n", m, m);
    fprintf(out, "    const char *text = \"{\";\n");
    fprintf(out, "    for (int64_t i = 0; i < map.length; i++) text = jabu_concat_n(5, text, i == 0 ? \"\" : \", \", ");
    write_text_of(gen, key, "map.keys[i]");
    fprintf(out, ", \": \", ");
    write_text_of(gen, value, "map.values[i]");
    fprintf(out, ");\n    return jabu_concat(text, \"}\");\n}\n\n");

    fprintf(out, "static %s keys_%s(%s map) {\n    %s result = { 0 };\n", kl, m, m, kl);
    fprintf(out, "    for (int64_t i = 0; i < map.length; i++) %s(&result, map.keys[i]);\n    return result;\n}\n\n",
            list_name(list_of(key), "add_"));
    Type maybe = find_opt(value);
    if (maybe != TYPE_ERROR) {
        char o[64];
        snprintf(o, sizeof(o), "%s", c_type(maybe));
        fprintf(out, "static %s getopt_%s(%s map, %s key) {\n    %s result = { 0 };\n", o, m, m, k, o);
        fprintf(out, "    int64_t found = find_%s(map, key);\n    if (found < 0) return result;\n", m);
        fprintf(out, "    result.has = true;\n    result.value = ");
        write_copy_of(gen, value, "map.values[found]");
        fprintf(out, ";\n    return result;\n}\n\n");
    }
    fprintf(out, "static %s values_%s(%s map) {\n    %s result = { 0 };\n", vl, m, m, vl);
    fprintf(out, "    for (int64_t i = 0; i < map.length; i++) %s(&result, ", list_name(list_of(value), "add_"));
    write_copy_of(gen, value, "map.values[i]");
    fprintf(out, ");\n    return result;\n}\n\n");
}

static void emit_wrapper_prototypes(Gen *gen) {
    FILE *out = gen->out;
    for (int i = 0; i < opt_type_count; i++) {
        Type type = TYPE_OPT + i;
        char o[64], t[160];
        snprintf(o, sizeof(o), "%s", c_type(type));
        snprintf(t, sizeof(t), "%s", c_type(inner_of(type)));
        fprintf(out, "static const char *str_%s(%s o);\n", o, o);
        fprintf(out, "static %s or_%s(%s o, %s fallback);\n", t, o, o, t);
        if (needs_copy(type)) fprintf(out, "static %s copy_%s(%s o);\n", o, o, o);
    }
    for (int i = 0; i < res_type_count; i++) {
        Type type = TYPE_RES + i;
        char r[64];
        snprintf(r, sizeof(r), "%s", c_type(type));
        if (ok_of(type) != TYPE_VOID) {
            fprintf(out, "static %s catch_%s(%s r, %s fallback);\n", c_type(ok_of(type)), r, r, c_type(ok_of(type)));
        }
        if (needs_copy(type)) fprintf(out, "static %s copy_%s(%s r);\n", r, r, r);
    }
}

static void emit_wrapper_functions(Gen *gen) {
    FILE *out = gen->out;
    for (int i = 0; i < opt_type_count; i++) {
        Type type = TYPE_OPT + i;
        char o[64], t[160];
        snprintf(o, sizeof(o), "%s", c_type(type));
        snprintf(t, sizeof(t), "%s", c_type(inner_of(type)));
        fprintf(out, "static const char *str_%s(%s o) {\n    if (!o.has) return \"none\";\n    return ", o, o);
        write_text_of(gen, inner_of(type), "o.value");
        fprintf(out, ";\n}\n\n");
        fprintf(out, "static %s or_%s(%s o, %s fallback) {\n    return o.has ? o.value : fallback;\n}\n\n", t, o, o, t);
        if (needs_copy(type)) {
            fprintf(out, "static %s copy_%s(%s o) {\n    if (o.has) o.value = ", o, o, o);
            write_copy_of(gen, inner_of(type), "o.value");
            fprintf(out, ";\n    return o;\n}\n\n");
        }
    }
    for (int i = 0; i < res_type_count; i++) {
        Type type = TYPE_RES + i;
        char r[64];
        snprintf(r, sizeof(r), "%s", c_type(type));
        if (ok_of(type) != TYPE_VOID) {
            char v[160];
            snprintf(v, sizeof(v), "%s", c_type(ok_of(type)));
            fprintf(out, "static %s catch_%s(%s r, %s fallback) {\n    return r.ok ? r.value : fallback;\n}\n\n", v, r, r, v);
        }
        if (needs_copy(type)) {
            fprintf(out, "static %s copy_%s(%s r) {\n", r, r, r);
            if (ok_of(type) != TYPE_VOID && needs_copy(ok_of(type))) {
                fprintf(out, "    if (r.ok) r.value = ");
                write_copy_of(gen, ok_of(type), "r.value");
                fprintf(out, ";\n");
            }
            if (needs_copy(fail_of(type))) {
                fprintf(out, "    if (!r.ok) r.error = ");
                write_copy_of(gen, fail_of(type), "r.error");
                fprintf(out, ";\n");
            }
            fprintf(out, "    return r;\n}\n\n");
        }
    }
}

static Type find_list(Type elem);
static Type find_res(Type value, Type error_type);

/* split, chars and join need the program's [str] type; index_of its int?, to_int its int ! str. */
static void emit_text_helpers(Gen *gen) {
    FILE *out = gen->out;
    Type strings = find_list(TYPE_STR);
    if (strings != TYPE_ERROR) {
        const char *l = c_type(strings);
        char list[32];
        snprintf(list, sizeof(list), "%s", l);
        fprintf(out, "static %s jabu_split_%s(const char *s, const char *sep) {\n", list, list);
        fprintf(out, "    %s result = { 0 };\n    size_t length = strlen(sep);\n", list);
        fprintf(out, "    if (length == 0) {\n        %s(&result, s);\n        return result;\n    }\n", list_name(strings, "add_"));
        fprintf(out, "    for (const char *found = strstr(s, sep); found != NULL; found = strstr(s, sep)) {\n");
        fprintf(out, "        %s(&result, jabu_str_part(s, (size_t)(found - s)));\n        s = found + length;\n    }\n", list_name(strings, "add_"));
        fprintf(out, "    %s(&result, s);\n    return result;\n}\n\n", list_name(strings, "add_"));
        fprintf(out, "static %s jabu_chars_%s(const char *s) {\n    %s result = { 0 };\n", list, list, list);
        fprintf(out, "    while (*s != '\\0') {\n        size_t length = jabu_utf8_char(s);\n");
        fprintf(out, "        %s(&result, jabu_str_part(s, length));\n        s += length;\n    }\n    return result;\n}\n\n", list_name(strings, "add_"));
        fprintf(out, "static const char *jabu_str_join_%s(%s list, const char *sep) {\n", list, list);
        fprintf(out, "    size_t size = 1, sep_length = strlen(sep);\n");
        fprintf(out, "    for (int64_t i = 0; i < list.length; i++) size += strlen(list.items[i]) + (i > 0 ? sep_length : 0);\n");
        fprintf(out, "    char *text = jabu_alloc(size);\n    char *p = text;\n");
        fprintf(out, "    for (int64_t i = 0; i < list.length; i++) {\n");
        fprintf(out, "        if (i > 0) {\n            memcpy(p, sep, sep_length);\n            p += sep_length;\n        }\n");
        fprintf(out, "        size_t length = strlen(list.items[i]);\n        memcpy(p, list.items[i], length);\n        p += length;\n    }\n");
        fprintf(out, "    *p = '\\0';\n    return text;\n}\n\n");
    }
    Type position = find_opt(TYPE_INT);
    if (position != TYPE_ERROR) {
        const char *o = c_type(position);
        char opt[32];
        snprintf(opt, sizeof(opt), "%s", o);
        fprintf(out, "static %s jabu_index_of_%s(const char *s, const char *part) {\n", opt, opt);
        fprintf(out, "    %s result = { 0 };\n    int64_t at = jabu_str_find(s, part);\n", opt);
        fprintf(out, "    if (at >= 0) {\n        result.has = true;\n        result.value = at;\n    }\n    return result;\n}\n\n");
    }
    Type number = find_res(TYPE_INT, TYPE_STR);
    if (number != TYPE_ERROR) {
        const char *r = c_type(number);
        char res[32];
        snprintf(res, sizeof(res), "%s", r);
        fprintf(out, "static %s jabu_to_int_%s(const char *s) {\n    %s result = { 0 };\n    bool ok = false;\n", res, res, res);
        fprintf(out, "    result.value = jabu_str_to_int(s, &ok);\n    result.ok = ok;\n");
        fprintf(out, "    if (!ok) result.error = jabu_concat_n(3, \"'\", s, \"' is not a whole number\");\n    return result;\n}\n\n");
    }
}

/* fn(req, res) { } without types: before anything is checked, each one gets its types
   from where it goes: a parameter, a struct field, a "let x: fn(...)" or a return. */

/* The parameter types of "fn(req: http.Request, int): str", names left out. 0 if it isn't one. */
static int fn_type_params(Token type, Token *out, int max, int *count) {
    const char *p = type.start;
    const char *end = type.start + type.length;
    while (end > p && (end[-1] == '?' || end[-1] == ' ')) end--;
    if (end - p < 4 || memcmp(p, "fn", 2) != 0) return 0;
    p += 2;
    while (p < end && *p == ' ') p++;
    if (p >= end || *p != '(') return 0;
    p++;
    *count = 0;
    int depth = 0;
    const char *piece = p;
    for (; p < end; p++) {
        if (*p == '(' || *p == '[' || *p == '{') {
            depth++;
        } else if (*p == ')' || *p == ']' || *p == '}') {
            if (depth == 0) break;
            depth--;
        } else if (*p == ',' && depth == 0) {
            if (*count < max) out[(*count)++] = without_param_name(trimmed(piece, p, type.line));
            piece = p + 1;
        }
    }
    Token last = without_param_name(trimmed(piece, p, type.line));
    if (last.length > 0 && *count < max) out[(*count)++] = last;
    return p < end;
}

static int uses_web(Gen *gen) {
    for (int i = 0; i < gen->program->struct_count; i++) {
        if (token_is(gen->program->structs[i].name, "std.web.Html")) return 1;
    }
    return 0;
}

static void fill_anon(Gen *gen, const Expr *value, Token wanted) {
    if (value == NULL || value->kind != EXPR_NAME || wanted.length == 0) return;
    FnDecl *fn = (FnDecl *)find_fn(gen, value->token);
    if (fn == NULL || !fn->is_anon) return;
    Token params[MAX_FN_PARAMS];
    int count = 0;
    if (!fn_type_params(wanted, params, MAX_FN_PARAMS, &count)) return;
    if (count != fn->param_count) {
        int untyped = 0;
        for (int i = 0; i < fn->param_count; i++) untyped |= fn->params[i].type.length == 0;
        if (untyped) {
            char wanted_count[32];
            char got_count[32];
            snprintf(wanted_count, sizeof(wanted_count), "%d value%s", count, count == 1 ? "" : "s");
            snprintf(got_count, sizeof(got_count), "%d", fn->param_count);
            gen->path = fn->path;
            error(gen, fn->name.line, "the function here takes %s, but this fn(...) has %s", wanted_count, got_count);
            for (int i = 0; i < fn->param_count; i++) {
                if (fn->params[i].type.length == 0) fn->params[i].type.length = -1;   /* already reported */
            }
        }
        return;
    }
    for (int i = 0; i < count; i++) {
        if (fn->params[i].type.length == 0) fn->params[i].type = params[i];
    }
    if (!fn->has_return_type && uses_web(gen) && returns_value(&fn->body)) {
        /* http.get("/", fn(req) { return <p>oi</p> }): it has to know it gives a response, to make one from the HTML */
        Type type = type_from_token(gen, wanted);
        Type result = is_fn(type) ? fn_of(type)->result : TYPE_ERROR;
        if (is_struct(result) && token_is(struct_of(result)->name, "std.http.Response")) {
            fn->return_type = struct_of(result)->name;
            fn->has_return_type = 1;
        }
    }
}

static void fill_anon_block(Gen *gen, const Block *block, const FnDecl *owner);

static void fill_anon_expr(Gen *gen, const Expr *expr, const FnDecl *owner) {
    if (expr == NULL) return;
    if (expr->kind == EXPR_CALL && expr->left != NULL && expr->left->kind == EXPR_NAME) {
        const FnDecl *callee = find_fn(gen, expr->left->token);
        if (callee != NULL && callee->param_count == expr->arg_count) {
            for (int i = 0; i < expr->arg_count; i++) fill_anon(gen, expr->args[i], callee->params[i].type);
        }
    }
    if (expr->kind == EXPR_STRUCT && expr->names != NULL) {
        for (int s = 0; s < gen->program->struct_count; s++) {
            const StructDecl *decl = &gen->program->structs[s];
            if (!same_name(decl->name, expr->token)) continue;
            for (int i = 0; i < expr->arg_count; i++) {
                const Param *field = find_field(decl, expr->names[i]);
                if (field != NULL) fill_anon(gen, expr->args[i], field->type);
            }
        }
    }
    fill_anon_expr(gen, expr->left, owner);
    fill_anon_expr(gen, expr->right, owner);
    for (int i = 0; i < expr->arg_count; i++) fill_anon_expr(gen, expr->args[i], owner);
    if (expr->kind == EXPR_MAP) {
        for (int i = 0; i < expr->arg_count; i++) fill_anon_expr(gen, expr->keys[i], owner);
    }
    if (expr->block != NULL) fill_anon_block(gen, expr->block, owner);
}

static void fill_anon_block(Gen *gen, const Block *block, const FnDecl *owner) {
    for (int i = 0; i < block->count; i++) {
        const Stmt *stmt = block->items[i];
        if (stmt->kind == STMT_LET && stmt->has_type) fill_anon(gen, stmt->value, stmt->type);
        if (stmt->kind == STMT_RETURN && owner->has_return_type) fill_anon(gen, stmt->value, owner->return_type);
        fill_anon_expr(gen, stmt->target, owner);
        fill_anon_expr(gen, stmt->value, owner);
        fill_anon_expr(gen, stmt->from, owner);
        fill_anon_expr(gen, stmt->to, owner);
        fill_anon_block(gen, &stmt->body, owner);
        fill_anon_block(gen, &stmt->else_body, owner);
    }
}

/* Gives 0 if a fn(req) { } was left without types: then nothing said what they are. */
static int fill_anon_types(Gen *gen) {
    const Program *program = gen->program;
    for (int i = 0; i < program->struct_count; i++) {
        const StructDecl *decl = &program->structs[i];
        for (int f = 0; f < decl->field_count; f++) fill_anon(gen, decl->fields[f].value, decl->fields[f].type);
    }
    /* twice: a fn(x) { } inside another one only gets its types after the outer one does */
    for (int round = 0; round < 2; round++) {
        for (int i = 0; i < program->fn_count; i++) fill_anon_block(gen, &program->fns[i].body, &program->fns[i]);
    }
    int ok = 1;
    for (int i = 0; i < program->fn_count; i++) {
        const FnDecl *fn = &program->fns[i];
        for (int p = 0; fn->is_anon && p < fn->param_count; p++) {
            if (fn->params[p].type.length < 0) ok = 0;
            if (fn->params[p].type.length == 0) {
                gen->path = fn->path;
                error(gen, fn->name.line, "can't tell the type of '%s' here: write it, like fn(%s: int)",
                      text(fn->params[p].name, 0), text(fn->params[p].name, 1));
                ok = 0;
            }
        }
    }
    return ok;
}

static void emit_functions(Gen *gen) {
    const Program *program = gen->program;
    FILE *out = gen->out;

    for (int i = 0; i < program->fn_count; i++) {
        if (program->fns[i].is_extern) continue;
        emit_signature(gen, &program->fns[i]);
        fprintf(out, ";\n");
    }
    fprintf(out, "\n");

    for (int i = 0; i < program->fn_count; i++) {
        const FnDecl *fn = &program->fns[i];
        gen->path = fn->path;
        if (fn->is_extern) {
            /* The runtime has it; only simple types can cross into C. */
            for (int p = 0; p < fn->param_count; p++) {
                Type type = type_from_token(gen, fn->params[p].type);
                if (type != TYPE_INT && type != TYPE_BOOL && type != TYPE_STR) {
                    error(gen, fn->name.line, "an extern function can only take int, bool and str%s%s", "", "");
                }
            }
            Type result = fn_result(gen, fn);
            if (result != TYPE_VOID && result != TYPE_INT && result != TYPE_BOOL && result != TYPE_STR) {
                error(gen, fn->name.line, "an extern function can only give back int, bool or str%s%s", "", "");
            }
            continue;
        }
        gen->local_count = 0;
        gen->depth = 0;
        gen->return_type = fn_result(gen, fn);
        gen->in_anon = fn->is_anon;
        if (!fn->is_anon) info_fn(gen, fn->name, fn);

        emit_signature(gen, fn);
        fprintf(out, " {\n");

        begin_scope(gen);
        for (int p = 0; p < fn->param_count; p++) {
            declare(gen, fn->params[p].name, type_from_token(gen, fn->params[p].type), 0);
        }
        gen->depth--;
        emit_block(gen, &fn->body);
        gen->depth++;

        if (is_res(gen->return_type) && ok_of(gen->return_type) == TYPE_VOID) {
            fprintf(out, "    return ((%s){ .ok = true });\n", c_type(gen->return_type));
        } else if (gen->return_type != TYPE_VOID) {
            fprintf(out, "    jabu_panic(\"function '%s' ended without returning a value\");\n", text(fn->name, 0));
        }
        end_scope(gen);
        fprintf(out, "}\n\n");
    }
}


/* A pub struct or pub fn of a package that uses a struct the package didn't mark pub:
   the people using the package get values of a type they can't even write. */
static const StructDecl *private_struct_in(Gen *gen, Type type, const char *path, int depth) {
    if (depth > 8 || type == TYPE_ERROR) return NULL;
    if (is_struct(type)) {
        const StructDecl *decl = struct_of(type);
        int same_file = decl->path == path || (decl->path != NULL && path != NULL && strcmp(decl->path, path) == 0);
        return same_file && !decl->is_pub ? decl : NULL;
    }
    const StructDecl *found = NULL;
    if (is_list(type)) found = private_struct_in(gen, elem_of(type), path, depth + 1);
    else if (is_map(type)) {
        found = private_struct_in(gen, key_of(type), path, depth + 1);
        if (found == NULL) found = private_struct_in(gen, value_of(type), path, depth + 1);
    } else if (is_opt(type)) found = private_struct_in(gen, inner_of(type), path, depth + 1);
    else if (is_res(type)) {
        found = private_struct_in(gen, ok_of(type), path, depth + 1);
        if (found == NULL) found = private_struct_in(gen, fail_of(type), path, depth + 1);
    } else if (is_fn(type)) {
        const FnType *fn = &fn_types[type - TYPE_FN];
        for (int i = 0; i < fn->param_count && found == NULL; i++) found = private_struct_in(gen, fn->params[i], path, depth + 1);
        if (found == NULL) found = private_struct_in(gen, fn->result, path, depth + 1);
    }
    return found;
}

static void warn_private(Gen *gen, const char *path, int line, const char *what, const StructDecl *decl) {
    Token name = last_part(decl->name);
    fprintf(stderr, "%s:%d: warning: %s uses the struct '%.*s', which is not pub, so who imports this file can't write its type. "
                    "Mark it 'pub struct %.*s'\n",
            path, line, what, name.length, name.start, name.length, name.start);
    (void)gen;
}

/* Only for the files other files import: in the program itself nobody else sees the types. */
static void check_public_types(Gen *gen, const char *main_path) {
    const Program *program = gen->program;
    for (int i = 0; i < program->struct_count; i++) {
        const StructDecl *decl = &program->structs[i];
        if (!decl->is_pub || decl->path == NULL || (main_path != NULL && strcmp(decl->path, main_path) == 0)) continue;
        if (strncmp(decl->path, "jabu/", 5) == 0 || strncmp(decl->path, "std/", 4) == 0) continue;
        gen->path = decl->path;
        for (int f = 0; f < decl->field_count; f++) {
            const StructDecl *hidden = private_struct_in(gen, type_from_token(gen, decl->fields[f].type), decl->path, 0);
            if (hidden == NULL) continue;
            char what[200];
            Token owner = last_part(decl->name);
            snprintf(what, sizeof(what), "the pub struct '%.*s', in its field '%.*s',", owner.length, owner.start,
                     decl->fields[f].name.length, decl->fields[f].name.start);
            warn_private(gen, decl->path, decl->fields[f].name.line, what, hidden);
        }
    }
    for (int i = 0; i < program->fn_count; i++) {
        const FnDecl *fn = &program->fns[i];
        if (!fn->is_pub || fn->is_extern || fn->path == NULL || (main_path != NULL && strcmp(fn->path, main_path) == 0)) continue;
        if (strncmp(fn->path, "jabu/", 5) == 0 || strncmp(fn->path, "std/", 4) == 0) continue;
        gen->path = fn->path;
        Token name = last_part(fn->name);
        char what[200];
        snprintf(what, sizeof(what), "the pub fn '%.*s'", name.length, name.start);
        const StructDecl *hidden = NULL;
        for (int p = 0; p < fn->param_count && hidden == NULL; p++) {
            hidden = private_struct_in(gen, type_from_token(gen, fn->params[p].type), fn->path, 0);
        }
        if (hidden == NULL && fn->has_return_type) {
            hidden = private_struct_in(gen, type_from_token(gen, fn->return_type), fn->path, 0);
        }
        if (hidden != NULL) warn_private(gen, fn->path, fn->name.line, what, hidden);
    }
}

/* json_T(json, v) writes a value of type T, for <script server>. */
static void emit_json_call(Gen *gen, Type type, const char *value) {
    if (!json_type(gen, type, 0)) fprintf(gen->out, "jabu_json_raw(json, \"null\");");
    else if (is_html(type)) fprintf(gen->out, "jabu_json_str(json, (%s).m_code);", value);
    else fprintf(gen->out, "%s_%s(json, %s);", type < TYPE_STRUCT ? "jabu_json" : "json", json_name(type), value);
}

static void emit_json_text(Gen *gen, const char *c, const char *name, const char *prefix) {
    fprintf(gen->out, "static const char *jsontext_%s(%s v) {\n    JabuJson json = { 0 };\n    %s_%s(&json, v);\n    return jabu_json_end(&json);\n}\n",
            name, c, prefix, name);
}

static void emit_json(Gen *gen) {
    FILE *out = gen->out;
    int counts[] = { gen->program->struct_count, list_type_count, map_type_count, opt_type_count };
    int starts[] = { TYPE_STRUCT, TYPE_LIST, TYPE_MAP, TYPE_OPT };
    for (int k = 0; k < 4; k++) {
        for (int i = 0; i < counts[k]; i++) {
            Type type = starts[k] + i;
            if (json_type(gen, type, 0)) fprintf(out, "static void json_%s(JabuJson *json, %s v);\n", c_type(type), c_type(type));
        }
    }
    for (int k = 0; k < 4; k++) {
        for (int i = 0; i < counts[k]; i++) {
            Type type = starts[k] + i;
            if (!json_type(gen, type, 0)) continue;
            fprintf(out, "static void json_%s(JabuJson *json, %s v) {\n", c_type(type), c_type(type));
            if (is_struct(type)) {
                const StructDecl *decl = struct_of(type);
                if (is_html(type)) {
                    fprintf(out, "    jabu_json_str(json, v.m_code);\n");
                } else {
                    fprintf(out, "    (void)v;\n    jabu_json_raw(json, \"{\");\n");
                    for (int f = 0; f < decl->field_count; f++) {
                        char value[160];
                        snprintf(value, sizeof(value), "v.m_%.100s", text(decl->fields[f].name, 1));
                        fprintf(out, "    jabu_json_raw(json, \"%s\\\"%s\\\":\");\n    ", f > 0 ? "," : "", text(decl->fields[f].name, 0));
                        emit_json_call(gen, type_from_token(gen, decl->fields[f].type), value);
                        fprintf(out, "\n");
                    }
                    fprintf(out, "    jabu_json_raw(json, \"}\");\n");
                }
            } else if (is_opt(type)) {
                fprintf(out, "    if (!v.has) { jabu_json_raw(json, \"null\"); return; }\n    ");
                emit_json_call(gen, inner_of(type), "v.value");
                fprintf(out, "\n");
            } else {
                int map = is_map(type);
                fprintf(out, "    jabu_json_raw(json, \"%s\");\n    for (int64_t i = 0; i < v.length; i++) {\n"
                             "        if (i > 0) jabu_json_raw(json, \",\");\n        ", map ? "{" : "[");
                if (map && key_of(type) == TYPE_INT) {
                    fprintf(out, "jabu_json_str(json, jabu_int_str(v.keys[i])); jabu_json_raw(json, \":\");\n        ");
                } else if (map) {
                    fprintf(out, "jabu_json_str(json, v.keys[i]); jabu_json_raw(json, \":\");\n        ");
                }
                emit_json_call(gen, map ? value_of(type) : elem_of(type), map ? "v.values[i]" : "v.items[i]");
                fprintf(out, "\n    }\n    jabu_json_raw(json, \"%s\");\n", map ? "}" : "]");
            }
            fprintf(out, "}\n");
            emit_json_text(gen, c_type(type), c_type(type), "json");
        }
    }
    emit_json_text(gen, "int64_t", "int", "jabu_json");
    emit_json_text(gen, "bool", "bool", "jabu_json");
    emit_json_text(gen, "const char *", "str", "jabu_json");
    fprintf(out, "\n");
}

int codegen_c(const Program *program, const char *path, FILE *out) {
    Gen gen;
    memset(&gen, 0, sizeof(gen));
    gen.program = program;
    gen.path = path;
    gen.out = out;
    current_program = program;

    free(infer_result);
    free(infer_state);
    infer_result = calloc((size_t)program->fn_count + 1, sizeof(Type));
    infer_state = calloc((size_t)program->fn_count + 1, 1);

    const FnDecl *main_fn = NULL;
    for (int i = 0; i < program->fn_count; i++) {
        const FnDecl *fn = &program->fns[i];
        gen.path = fn->path;
        for (int j = 0; j < i; j++) {
            if (same_name(program->fns[j].name, fn->name)) {
                error(&gen, fn->name.line, "function '%s' is defined twice%s", text(fn->name, 0), "");
            }
        }
        if (token_is(fn->name, "print") || token_is(fn->name, "input")) {
            error(&gen, fn->name.line, "'%s' is already a built-in function%s", text(fn->name, 0), "");
        }
        if (token_is(fn->name, "main")) main_fn = fn;
    }

    int check_only = out == NULL;
    gen.path = path;
    if (main_fn == NULL && !check_only) {
        error(&gen, 1, "the program needs a 'fn main()'%s%s", "", "");
        return 0;
    }
    if (main_fn != NULL) gen.path = main_fn->path;
    if (main_fn != NULL && (main_fn->param_count > 0 || main_fn->has_return_type)) {
        error(&gen, main_fn->name.line, "'main' takes no values and returns nothing%s%s", "", "");
    }

    list_type_count = 0;
    fn_type_count = 0;
    map_type_count = 0;
    opt_type_count = 0;
    res_type_count = 0;
    if (!check_structs(&gen)) return 0;
    check_public_types(&gen, main_fn != NULL ? main_fn->path : path);

#ifdef _WIN32
    FILE *sink = fopen("NUL", "w");
#else
    FILE *sink = fopen("/dev/null", "w");
#endif
    if (sink == NULL) {
        fprintf(stderr, "error: could not create a temporary file\n");
        return 0;
    }
    if (!fill_anon_types(&gen)) {
        fclose(sink);
        return 0;
    }
    gen.out = sink;
    emit_functions(&gen);
    fclose(sink);
    gen.out = out;
    if (check_only) return !gen.had_error;
    if (gen.had_error) return 0;

    for (int i = 0; runtime[i] != NULL; i++) {
        if (strcmp(runtime[i], "@gc\n") == 0) {
            for (int g = 0; gc_runtime[g] != NULL; g++) fputs(gc_runtime[g], out);
        } else {
            fputs(runtime[i], out);
        }
    }
    for (int i = 0; text_runtime[i] != NULL; i++) fputs(text_runtime[i], out);
    for (int i = 0; std_core_runtime[i] != NULL; i++) fputs(std_core_runtime[i], out);

    /* The C part of each std module the program uses: its extern functions are named std.fs.read_raw. */
    for (int s = 0; std_runtimes[s].name != NULL; s++) {
        char prefix[80];
        snprintf(prefix, sizeof(prefix), "std.%s.", std_runtimes[s].name);
        int used = 0;
        for (int f = 0; f < program->fn_count; f++) {
            Token name = program->fns[f].name;
            if (program->fns[f].is_extern && (size_t)name.length > strlen(prefix) &&
                memcmp(name.start, prefix, strlen(prefix)) == 0) {
                used = 1;
            }
        }
        for (int i = 0; used && std_runtimes[s].lines[i] != NULL; i++) fputs(std_runtimes[s].lines[i], out);
    }

    for (int i = 0; i < program->struct_count; i++) {
        const char *name = c_name(program->structs[i].name, 0);
        fprintf(out, "typedef struct s_%s s_%s;\n", name, name);
    }
    for (int i = 0; i < list_type_count; i++) {
        const char *name = c_type(TYPE_LIST + i);
        fprintf(out, "typedef struct %s %s;\n", name, name);
    }
    for (int i = 0; i < map_type_count; i++) {
        const char *name = c_type(TYPE_MAP + i);
        fprintf(out, "typedef struct %s %s;\n", name, name);
    }
    for (int i = 0; i < opt_type_count; i++) {
        const char *name = c_type(TYPE_OPT + i);
        fprintf(out, "typedef struct %s %s;\n", name, name);
    }
    for (int i = 0; i < res_type_count; i++) {
        const char *name = c_type(TYPE_RES + i);
        fprintf(out, "typedef struct %s %s;\n", name, name);
    }
    for (int i = 0; i < fn_type_count; i++) {
        const FnType *fn = &fn_types[i];
        fprintf(out, "typedef %s (*fn%d)(", c_type(fn->result), i);
        if (fn->param_count == 0) fprintf(out, "void");
        for (int p = 0; p < fn->param_count; p++) {
            fprintf(out, "%s%s", p > 0 ? ", " : "", c_type(fn->params[p]));
        }
        fprintf(out, ");\n");
    }
    fprintf(out, "\n");

    for (int i = 0; i < list_type_count; i++) {
        Type list = TYPE_LIST + i;
        fprintf(out, "struct %s {\n    %s *items;\n    int64_t length;\n    int64_t capacity;\n};\n\n", c_type(list), c_type(elem_of(list)));
    }
    for (int i = 0; i < map_type_count; i++) {
        Type map = TYPE_MAP + i;
        char key[160];
        snprintf(key, sizeof(key), "%s", c_type(key_of(map)));
        fprintf(out, "struct %s {\n    %s *keys;\n    %s *values;\n    int64_t length;\n    int64_t capacity;\n"
                     "    int64_t *slots;\n    int64_t slot_count;\n};\n\n", c_type(map), key, c_type(value_of(map)));
    }

    int *state = calloc((size_t)program->struct_count + 1, sizeof(int));
    memset(opt_done, 0, sizeof(opt_done));
    memset(res_done, 0, sizeof(res_done));
    for (int i = 0; i < program->struct_count; i++) {
        if (!emit_struct(&gen, i, state)) {
            free(state);
            return 0;
        }
    }
    for (int i = 0; i < opt_type_count; i++) emit_wrapper(&gen, TYPE_OPT + i, state);
    for (int i = 0; i < res_type_count; i++) emit_wrapper(&gen, TYPE_RES + i, state);
    free(state);
    if (gen.had_error) return 0;

    for (int i = 0; i < program->struct_count; i++) {
        Type type = TYPE_STRUCT + i;
        const char *name = c_name(program->structs[i].name, 0);
        fprintf(out, "static const char *str_%s(s_%s v);\n", name, name);
        if (needs_copy(type)) {
            fprintf(out, "static %s %s(%s v);\n", c_type(type), copy_func(type), c_type(type));
        }
    }
    for (int i = 0; i < list_type_count; i++) {
        emit_list_prototypes(&gen, TYPE_LIST + i);
    }
    for (int i = 0; i < map_type_count; i++) {
        emit_map_prototypes(&gen, TYPE_MAP + i);
    }
    emit_wrapper_prototypes(&gen);
    fprintf(out, "\n");

    for (int i = 0; i < list_type_count; i++) {
        emit_list_functions(&gen, TYPE_LIST + i);
    }
    for (int i = 0; i < map_type_count; i++) {
        emit_map_functions(&gen, TYPE_MAP + i);
    }
    emit_wrapper_functions(&gen);
    emit_text_helpers(&gen);
    for (int i = 0; i < program->struct_count; i++) {
        emit_struct_to_text(&gen, &program->structs[i]);
        emit_struct_copy(&gen, i);
    }

    static const char island[] = "std.webjs.island_raw";
    for (int i = 0; i < program->fn_count; i++) {
        if (token_is(program->fns[i].name, island)) emit_json(&gen);
    }

    emit_functions(&gen);

    fprintf(out, "int main(int argc, char **argv) {\n    char jabu_stack_base;\n    jabu_gc_init(&jabu_stack_base);\n    jabu_argc = argc;\n    jabu_argv = argv;\n#ifdef _WIN32\n    SetConsoleOutputCP(65001);\n    SetConsoleCP(65001);\n#endif\n    f_main();\n    return 0;\n}\n");
    return !gen.had_error;
}
