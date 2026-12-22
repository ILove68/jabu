#ifndef _WIN32
#define _XOPEN_SOURCE 700
#endif

#include "module.h"
#include "package.h"
#include "parser.h"
#include "system.h"
#include "std_embedded.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_MODULES 256

typedef struct {
    char *path;     /* the path as it is shown in messages */
    char *full;     /* the full path, to find a file imported twice */
    char *source;
    Program program;
    char prefix[128]; /* "" for the main file, "math." for math.jabu */
    int *imports;   /* the module each import of this file points to */
} Module;

static Module modules[MAX_MODULES];
static int module_count = 0;
static Arena *arena;
static int had_error = 0;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
static void error(const Module *module, int line, const char *format, const char *a, const char *b) {
    had_error = 1;
    fprintf(stderr, "%s:%d: error: ", module->path, line);
    fprintf(stderr, format, a, b);
    fprintf(stderr, "\n");
}
#pragma GCC diagnostic pop

static char *copy_text(const char *start, size_t length) {
    char *text = malloc(length + 1);
    if (text == NULL) return NULL;
    memcpy(text, start, length);
    text[length] = '\0';
    return text;
}

/* The full path of a file that exists, or NULL. */
static char *full_path(const char *path) {
#ifdef _WIN32
    /* Unlike realpath, _fullpath does not check that the file exists. */
    char *full = _fullpath(NULL, path, 0);
    if (full != NULL && !file_exists(full)) {
        free(full);
        return NULL;
    }
    return full;
#else
    return realpath(path, NULL);
#endif
}

static int same_file(const char *a, const char *b) {
#ifdef _WIN32
    return _stricmp(a, b) == 0;
#else
    return strcmp(a, b) == 0;
#endif
}

static int add_module(const char *path, char *full, const char *prefix) {
    Module *module = &modules[module_count];
    memset(module, 0, sizeof(*module));
    module->path = copy_text(path, strlen(path));
    module->full = full;
    snprintf(module->prefix, sizeof(module->prefix), "%s", prefix);
    return module_count++;
}

/* "src/core/../api/rest.jabu" becomes "src/api/rest.jabu", so messages show the real place. */
static void tidy_path(char *path) {
    char *parts[256];
    int count = 0;
    int absolute = path[0] == '/' || path[0] == '\\';
    char *copy = path + absolute;
    char *start = copy;
    for (char *p = copy;; p++) {
        if (*p == '/' || *p == '\\' || *p == '\0') {
            int end = *p == '\0';
            *p = '\0';
            if (strcmp(start, ".") == 0 || start[0] == '\0') {
                /* "a/./b" and "a//b" are "a/b" */
            } else if (strcmp(start, "..") == 0 && count > 0 && strcmp(parts[count - 1], "..") != 0) {
                count--;
            } else if (count < 256) {
                parts[count++] = start;
            }
            if (end) break;
            start = p + 1;
        }
    }
    char tidy[4096];
    size_t length = 0;
    if (absolute) tidy[length++] = '/';
    for (int i = 0; i < count && length < sizeof(tidy) - 1; i++) {
        size_t size = strlen(parts[i]);
        if (length + size + 2 >= sizeof(tidy)) break;
        if (i > 0) tidy[length++] = '/';
        memcpy(tidy + length, parts[i], size);
        length += size;
    }
    tidy[length] = '\0';
    memcpy(path, tidy, length + 1);
}

/* The path of an import, next to the file that imports it: "src/main.jabu" + "math" is "src/math.jabu". */
static char *import_path(const Module *from, Token path) {
    size_t folder = 0;
    for (size_t i = 0; from->path[i] != '\0'; i++) {
        if (from->path[i] == '/' || from->path[i] == '\\') folder = i + 1;
    }
    int has_extension = path.length > 5 && memcmp(path.start + path.length - 5, ".jabu", 5) == 0;
    size_t length = folder + (size_t)path.length + (has_extension ? 0 : 5);

    char *result = malloc(length + 1);
    if (result == NULL) return NULL;
    memcpy(result, from->path, folder);
    memcpy(result + folder, path.start, (size_t)path.length);
    if (!has_extension) memcpy(result + folder + path.length, ".jabu", 5);
    result[length] = '\0';
    tidy_path(result);
    return result;
}

static void load_imports(int index) {
    Module *module = &modules[index];
    Program *program = &module->program;
    module->imports = arena_alloc(arena, sizeof(int) * (size_t)(program->import_count + 1));

    for (int i = 0; i < program->import_count; i++) {
        Import *import = &program->imports[i];
        char name[100];
        snprintf(name, sizeof(name), "%.*s", import->name.length, import->name.start);
        module->imports[i] = -1;

        for (int j = 0; j < i && !import->is_selective; j++) {
            if (program->imports[j].is_selective) continue;
            Token other = program->imports[j].name;
            if (other.length == import->name.length && memcmp(other.start, import->name.start, (size_t)other.length) == 0) {
                error(module, import->path.line, "module '%s' is imported twice%s", name, "");
            }
        }

        /* The standard library lives inside the compiler: jabu/fs (or std/fs) is std_sources["fs"]. */
        int std_prefix = 0;
        if (import->path.length > 4 && memcmp(import->path.start, "std/", 4) == 0) std_prefix = 4;
        if (import->path.length > 5 && memcmp(import->path.start, "jabu/", 5) == 0) std_prefix = 5;
        if (std_prefix > 0) {
            char std_name[64];
            snprintf(std_name, sizeof(std_name), "%.*s", import->path.length - std_prefix, import->path.start + std_prefix);
            char written[80];
            snprintf(written, sizeof(written), "%.*s", import->path.length, import->path.start);
            int known = 0;
            for (int s = 0; std_sources[s].name != NULL; s++) {
                if (strcmp(std_sources[s].name, std_name) == 0) known = 1;
            }
            if (!known) {
                error(module, import->path.line, "there is no %s (the standard library has fs, time, env, http, json, ws and term)%s", written, "");
                continue;
            }
            char key[80];
            snprintf(key, sizeof(key), "std:%s", std_name);
            int found = -1;
            for (int m = 0; m < module_count; m++) {
                if (strcmp(modules[m].full, key) == 0) found = m;
            }
            if (found < 0) {
                char path[80];
                char prefix[80];
                snprintf(path, sizeof(path), "jabu/%s.jabu", std_name);
                snprintf(prefix, sizeof(prefix), "std.%s.", std_name);
                found = add_module(path, copy_text(key, strlen(key)), prefix);
            }
            module->imports[i] = found;
            continue;
        }

        char *path = import_path(module, import->path);
        char *full = path != NULL ? full_path(path) : NULL;
        if (full == NULL) {
            /* Not a file next to this one: maybe a package in jabu_modules. */
            char folder[1024];
            snprintf(folder, sizeof(folder), "%s", module->full);
            char *last = NULL;
            for (char *p = folder; *p != '\0'; p++) {
                if (*p == '/' || *p == '\\') last = p;
            }
            if (last != NULL) *last = '\0';
            char *package = package_import_path(folder, import->path.start, import->path.length);
            if (package != NULL) {
                full = full_path(package);
                if (full != NULL) {
                    free(path);
                    path = package;
                } else {
                    free(package);
                }
            }
        }
        if (full == NULL) {
            int bare = memchr(import->path.start, '/', (size_t)import->path.length) == NULL &&
                       memchr(import->path.start, '\\', (size_t)import->path.length) == NULL;
            if (bare) {
                error(module, import->path.line, "could not find '%s': there is no file or installed package with that name. "
                      "If it is a package, install it with: jabu install %s", name, name);
            } else {
                error(module, import->path.line, "could not find module '%s': there is no %s", name, path != NULL ? path : "?");
            }
            free(path);
            continue;
        }

        int found = -1;
        for (int m = 0; m < module_count; m++) {
            if (same_file(modules[m].full, full)) found = m;
        }
        if (found >= 0) {
            free(full);
        } else {
            /* Two files can have the same name (utils.jabu in two packages): the second one gets a number. */
            char file_name[100];
            int file_length = 0;
            for (int c = 0; c < import->path.length; c++) {
                char ch = import->path.start[c];
                if (ch == '/' || ch == '\\') {
                    file_length = 0;
                } else if (file_length < (int)sizeof(file_name) - 1) {
                    file_name[file_length++] = ch;
                }
            }
            if (file_length > 5 && memcmp(file_name + file_length - 5, ".jabu", 5) == 0) file_length -= 5;
            file_name[file_length] = '\0';

            char prefix[128];
            snprintf(prefix, sizeof(prefix), "%s.", file_name);
            for (int number = 2, taken = 1; taken; number++) {
                taken = 0;
                for (int m = 1; m < module_count; m++) {
                    if (strcmp(modules[m].prefix, prefix) == 0) taken = 1;
                }
                if (taken) snprintf(prefix, sizeof(prefix), "%s_%d.", file_name, number);
            }
            if (module_count == MAX_MODULES) {
                error(module, import->path.line, "too many modules in one program%s%s", "", "");
                free(full);
                free(path);
                continue;
            }
            found = add_module(path, full, prefix);
        }
        module->imports[i] = found;
        free(path);
    }
}

/* Renaming */

static int same(Token a, const char *start, int length) {
    return a.length == length && memcmp(a.start, start, (size_t)length) == 0;
}

static const FnDecl *find_fn(const Module *module, const char *start, int length) {
    for (int i = 0; i < module->program.fn_count; i++) {
        if (same(module->program.fns[i].name, start, length)) return &module->program.fns[i];
    }
    return NULL;
}

static const StructDecl *find_struct(const Module *module, const char *start, int length) {
    for (int i = 0; i < module->program.struct_count; i++) {
        if (same(module->program.structs[i].name, start, length)) return &module->program.structs[i];
    }
    return NULL;
}

static int own_fn(const Module *module, Token name) {
    return find_fn(module, name.start, name.length) != NULL;
}

static int own_struct(const Module *module, const char *start, int length) {
    return find_struct(module, start, length) != NULL;
}

/* Something from another module can only be used if it is marked with 'pub'. */
static void check_public(const Module *module, int target, const char *qualifier, int qualifier_length,
                         const char *name, int length, int line) {
    if (&modules[target] == module) return;
    const FnDecl *fn = find_fn(&modules[target], name, length);
    const StructDecl *decl = find_struct(&modules[target], name, length);
    if ((fn != NULL && !fn->is_pub) || (decl != NULL && !decl->is_pub)) {
        char full[200];
        snprintf(full, sizeof(full), "%.*s.%.*s", qualifier_length, qualifier, length, name);
        error(module, line, "'%s' is private: mark it with 'pub' in %s to use it here", full, modules[target].path);
    }
}

static int imported(const Module *module, const char *start, int length) {
    for (int i = 0; i < module->program.import_count; i++) {
        if (module->program.imports[i].is_selective) continue;
        if (same(module->program.imports[i].name, start, length)) return module->imports[i];
    }
    return -1;
}

/* A name brought by "import math: dobro". Gives the module, and the name inside it in *original. */
static int picked(const Module *module, const char *start, int length, Token *original) {
    for (int i = 0; i < module->program.import_count; i++) {
        const Import *import = &module->program.imports[i];
        for (int p = 0; p < import->pick_count; p++) {
            if (same(import->aliases[p], start, length) && module->imports[i] >= 0) {
                *original = import->picks[p];
                return module->imports[i];
            }
        }
    }
    return -1;
}

/* Every picked name must exist in its module, be 'pub', and not clash with a name of this file. */
static void check_picks(const Module *module) {
    const Program *program = &module->program;
    for (int i = 0; i < program->import_count; i++) {
        const Import *import = &program->imports[i];
        int target = module->imports[i];
        if (target < 0) continue;
        for (int p = 0; p < import->pick_count; p++) {
            Token pick = import->picks[p];
            Token alias = import->aliases[p];
            char name[100];
            char where[100];
            snprintf(name, sizeof(name), "%.*s", pick.length, pick.start);
            snprintf(where, sizeof(where), "%.*s", import->path.length, import->path.start);
            const FnDecl *fn = find_fn(&modules[target], pick.start, pick.length);
            const StructDecl *decl = find_struct(&modules[target], pick.start, pick.length);
            if (fn == NULL && decl == NULL) {
                error(module, pick.line, "'%s' is not in %s", name, where);
                continue;
            }
            if ((fn != NULL && !fn->is_pub) || (decl != NULL && !decl->is_pub)) {
                error(module, pick.line, "'%s' is private: mark it with 'pub' in %s to import it", name, modules[target].path);
                continue;
            }
            char local[100];
            snprintf(local, sizeof(local), "%.*s", alias.length, alias.start);
            if (own_fn(module, alias) || own_struct(module, alias.start, alias.length)) {
                error(module, alias.line, "'%s' is already a name in this file, import it with another name: %s as other", local, name);
            }
            for (int j = 0; j < program->import_count; j++) {
                const Import *other = &program->imports[j];
                for (int q = 0; q < other->pick_count; q++) {
                    if ((j < i || (j == i && q < p)) && same(other->aliases[q], alias.start, alias.length)) {
                        error(module, alias.line, "'%s' is imported twice, use 'as' to give one of them another name%s", local, "");
                    }
                }
            }
        }
    }
}

static Token make_token(const char *a, const char *b, int b_length, int line) {
    size_t a_length = strlen(a);
    char *text = arena_alloc(arena, a_length + (size_t)b_length + 1);
    memcpy(text, a, a_length);
    memcpy(text + a_length, b, (size_t)b_length);
    text[a_length + (size_t)b_length] = '\0';
    Token token = { TOKEN_IDENT, text, (int)(a_length + (size_t)b_length), line };
    return token;
}

static int is_space(char c) {
    return c == ' ' || c == '\t';
}

/* "q.Name" with q an imported module, or "Name" defined in this module. */
static Token rename_type_name(const Module *module, Token name) {
    const char *dot = memchr(name.start, '.', (size_t)name.length);
    if (dot == NULL) {
        if (own_struct(module, name.start, name.length)) {
            if (module->prefix[0] != '\0') return make_token(module->prefix, name.start, name.length, name.line);
            return name;
        }
        Token original;
        int target = picked(module, name.start, name.length, &original);
        if (target >= 0 && find_struct(&modules[target], original.start, original.length) != NULL) {
            return make_token(modules[target].prefix, original.start, original.length, name.line);
        }
        return name;
    }

    const char *end = dot;
    while (end > name.start && is_space(end[-1])) end--;
    const char *after = dot + 1;
    while (after < name.start + name.length && is_space(*after)) after++;

    int target = imported(module, name.start, (int)(end - name.start));
    if (target < 0) {
        char text[100];
        snprintf(text, sizeof(text), "%.*s", (int)(end - name.start), name.start);
        error(module, name.line, "module '%s' is not imported (add 'import %s')", text, text);
        return name;
    }
    int length = (int)(name.start + name.length - after);
    check_public(module, target, name.start, (int)(end - name.start), after, length, name.line);
    return make_token(modules[target].prefix, after, length, name.line);
}

static int is_name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

/* Renames every name inside a type: [Point], fn(math.Point, int): str. */
static Token rename_type(const Module *module, Token type) {
    char text[1024];
    size_t length = 0;
    int changed = 0;
    const char *p = type.start;
    const char *end = type.start + type.length;

    while (p < end && length + 1 < sizeof(text)) {
        if (!is_name_char(*p) || (*p >= '0' && *p <= '9')) {
            text[length++] = *p++;
            continue;
        }
        const char *start = p;
        while (p < end && is_name_char(*p)) p++;
        const char *after = p;
        while (after < end && is_space(*after)) after++;
        if (after < end && *after == '.') {
            after++;
            while (after < end && is_space(*after)) after++;
            if (after < end && is_name_char(*after)) {
                while (after < end && is_name_char(*after)) after++;
                p = after;
            }
        }
        Token name = { TOKEN_IDENT, start, (int)(p - start), type.line };
        int keyword = same(name, "fn", 2) || same(name, "int", 3) || same(name, "bool", 4) || same(name, "str", 3);
        Token renamed = keyword ? name : rename_type_name(module, name);
        if (renamed.start != name.start || renamed.length != name.length) changed = 1;
        if (length + (size_t)renamed.length >= sizeof(text)) break;
        memcpy(text + length, renamed.start, (size_t)renamed.length);
        length += (size_t)renamed.length;
    }
    if (!changed) return type;
    return make_token("", text, (int)length, type.line);
}

/* The variables visible at this point, so a variable with the name of a function stays a variable. */
#define MAX_SCOPE 1024
static Token scope[MAX_SCOPE];
static int scope_count = 0;

static void declare(Token name) {
    if (scope_count < MAX_SCOPE) scope[scope_count++] = name;
}

static int is_variable(Token name) {
    for (int i = scope_count - 1; i >= 0; i--) {
        if (same(scope[i], name.start, name.length)) return 1;
    }
    return 0;
}

static void rename_expr(const Module *module, Expr *expr);
static void rename_block(const Module *module, Block *block);

static void rename_exprs(const Module *module, Expr **exprs, int count) {
    for (int i = 0; i < count; i++) rename_expr(module, exprs[i]);
}

static void rename_expr(const Module *module, Expr *expr) {
    if (expr == NULL) return;

    if (expr->kind == EXPR_FIELD && expr->left->kind == EXPR_NAME && !is_variable(expr->left->token)) {
        /* math.dobro, called or used as a value */
        Token qualifier = expr->left->token;
        int target = imported(module, qualifier.start, qualifier.length);
        if (target >= 0) {
            Token name = expr->token;
            check_public(module, target, qualifier.start, qualifier.length, name.start, name.length, name.line);
            expr->kind = EXPR_NAME;
            expr->token = make_token(modules[target].prefix, name.start, name.length, name.line);
            expr->left = NULL;
            return;
        }
        /* import math: dobro, and then math.triplo() */
        for (int i = 0; i < module->program.import_count; i++) {
            const Import *import = &module->program.imports[i];
            if (import->is_selective && same(import->name, qualifier.start, qualifier.length)) {
                char text[100];
                char path[100];
                snprintf(text, sizeof(text), "%.*s", qualifier.length, qualifier.start);
                snprintf(path, sizeof(path), "%.*s", import->path.length, import->path.start);
                error(module, qualifier.line, "only some names of '%s' were imported. Add the name after the ':' "
                      "or also write: import %s", text, path);
                return;
            }
        }
    }
    if (expr->kind == EXPR_NAME) {
        Token name = expr->token;
        if (is_variable(name)) return;
        if (own_fn(module, name)) {
            if (module->prefix[0] != '\0') expr->token = make_token(module->prefix, name.start, name.length, name.line);
            return;
        }
        Token original;
        int target = picked(module, name.start, name.length, &original);
        if (target >= 0 && find_fn(&modules[target], original.start, original.length) != NULL) {
            expr->token = make_token(modules[target].prefix, original.start, original.length, name.line);
        }
        return;
    }

    rename_expr(module, expr->left);
    rename_expr(module, expr->right);
    rename_exprs(module, expr->args, expr->arg_count);
    if (expr->kind == EXPR_MAP) rename_exprs(module, expr->keys, expr->arg_count);
    if (expr->block != NULL) {
        /* catch e { ... } */
        int before = scope_count;
        if (expr->has_name) declare(expr->name);
        rename_block(module, expr->block);
        scope_count = before;
    }
    if (expr->kind == EXPR_STRUCT) {
        expr->token = rename_type_name(module, expr->token);
    }
}

/* A variable with the name of an imported module would make "user.name()" mean two things. */
static void check_not_module(const Module *module, Token name) {
    if (imported(module, name.start, name.length) < 0) return;
    char text[100];
    snprintf(text, sizeof(text), "%.*s", name.length, name.start);
    error(module, name.line, "'%s' is the name of an imported module, pick another name%s", text, "");
}

static void rename_block(const Module *module, Block *block) {
    int outer = scope_count;
    for (int i = 0; i < block->count; i++) {
        Stmt *stmt = block->items[i];
        if (stmt->kind == STMT_LET || stmt->kind == STMT_FOR) check_not_module(module, stmt->name);
        if (stmt->has_second) check_not_module(module, stmt->second);
        if (stmt->has_type) stmt->type = rename_type(module, stmt->type);
        rename_expr(module, stmt->target);
        rename_expr(module, stmt->value);
        rename_expr(module, stmt->from);
        rename_expr(module, stmt->to);
        if (stmt->kind == STMT_IF && stmt->is_let) {
            int before = scope_count;
            declare(stmt->name);
            rename_block(module, &stmt->body);
            scope_count = before;
        } else if (stmt->kind == STMT_FOR) {
            int before = scope_count;
            declare(stmt->name);
            if (stmt->has_second) declare(stmt->second);
            rename_block(module, &stmt->body);
            scope_count = before;
        } else {
            rename_block(module, &stmt->body);
        }
        rename_block(module, &stmt->else_body);
        if (stmt->kind == STMT_LET) declare(stmt->name);
    }
    scope_count = outer;
}

static void rename_module(Module *module) {
    Program *program = &module->program;
    for (int i = 0; i < program->fn_count; i++) {
        FnDecl *fn = &program->fns[i];
        scope_count = 0;
        for (int p = 0; p < fn->param_count; p++) {
            check_not_module(module, fn->params[p].name);
            fn->params[p].type = rename_type(module, fn->params[p].type);
            declare(fn->params[p].name);
        }
        if (fn->has_return_type) fn->return_type = rename_type(module, fn->return_type);
        rename_block(module, &fn->body);
    }
    for (int i = 0; i < program->struct_count; i++) {
        StructDecl *decl = &program->structs[i];
        for (int f = 0; f < decl->field_count; f++) {
            decl->fields[f].type = rename_type(module, decl->fields[f].type);
            rename_expr(module, decl->fields[f].value);
        }
    }
}

/* Done after every module is renamed, since renaming looks up the names a module defines. */
static void rename_declarations(Module *module) {
    if (module->prefix[0] == '\0') return;
    Program *program = &module->program;
    for (int i = 0; i < program->fn_count; i++) {
        Token name = program->fns[i].name;
        program->fns[i].name = make_token(module->prefix, name.start, name.length, name.line);
    }
    for (int i = 0; i < program->struct_count; i++) {
        Token name = program->structs[i].name;
        program->structs[i].name = make_token(module->prefix, name.start, name.length, name.line);
    }
}

/* The editor sends the text of the file it has open, which may not be saved yet. */
static char *main_text = NULL;

void module_main_source(char *text) {
    main_text = text;
}

const char *module_main_text(void) {
    return module_count > 0 ? modules[0].source : NULL;
}

int load_program(const char *path, Arena *program_arena, Program *program) {
    arena = program_arena;
    had_error = 0;
    module_count = 0;

    char *full = full_path(path);
    if (full == NULL && main_text != NULL) {
        /* the editor's text of a file that isn't on disk yet */
        size_t size = strlen(path) + 1;
        full = malloc(size);
        if (full != NULL) memcpy(full, path, size);
    }
    if (full == NULL) {
        fprintf(stderr, "error: could not read %s\n", path);
        return 0;
    }
    add_module(path, full, "");

    /* Each module can add more modules to the list while it is loaded. */
    for (int i = 0; i < module_count; i++) {
        Module *module = &modules[i];
        int is_std = strncmp(module->full, "std:", 4) == 0;
        if (is_std) {
            /* Joins the lines of the embedded source. */
            const char *name = module->full + 4;
            const char **lines = NULL;
            for (int s = 0; std_sources[s].name != NULL; s++) {
                if (strcmp(std_sources[s].name, name) == 0) lines = std_sources[s].lines;
            }
            size_t size = 1;
            for (int l = 0; lines != NULL && lines[l] != NULL; l++) size += strlen(lines[l]);
            module->source = malloc(size);
            if (module->source != NULL) {
                module->source[0] = '\0';
                for (int l = 0; lines != NULL && lines[l] != NULL; l++) strcat(module->source, lines[l]);
            }
        } else if (i == 0 && main_text != NULL) {
            module->source = main_text;
            main_text = NULL;
        } else {
            module->source = read_file(module->path);
        }
        if (module->source == NULL) {
            fprintf(stderr, "error: could not read %s\n", module->path);
            had_error = 1;
            continue;
        }
        if (!parse_program(module->source, module->path, arena, &module->program)) {
            had_error = 1;
            continue;
        }
        for (int f = 0; f < module->program.fn_count && !is_std; f++) {
            if (module->program.fns[f].is_extern) {
                error(module, module->program.fns[f].name.line, "'extern' is only for the standard library%s%s", "", "");
            }
        }
        load_imports(i);
    }
    if (had_error) return 0;

    for (int i = 0; i < module_count; i++) check_picks(&modules[i]);
    if (had_error) return 0;
    for (int i = 0; i < module_count; i++) rename_module(&modules[i]);
    if (had_error) return 0;
    for (int i = 0; i < module_count; i++) rename_declarations(&modules[i]);

    int fn_count = 0;
    int struct_count = 0;
    for (int i = 0; i < module_count; i++) {
        fn_count += modules[i].program.fn_count;
        struct_count += modules[i].program.struct_count;
    }

    memset(program, 0, sizeof(*program));
    program->fns = arena_alloc(arena, sizeof(FnDecl) * (size_t)(fn_count + 1));
    program->structs = arena_alloc(arena, sizeof(StructDecl) * (size_t)(struct_count + 1));
    for (int i = 0; i < module_count; i++) {
        const Program *part = &modules[i].program;
        if (part->fn_count > 0) {
            memcpy(program->fns + program->fn_count, part->fns, sizeof(FnDecl) * (size_t)part->fn_count);
            program->fn_count += part->fn_count;
        }
        if (part->struct_count > 0) {
            memcpy(program->structs + program->struct_count, part->structs, sizeof(StructDecl) * (size_t)part->struct_count);
            program->struct_count += part->struct_count;
        }
    }
    return 1;
}

void free_modules(void) {
    for (int i = 0; i < module_count; i++) {
        free(modules[i].path);
        free(modules[i].full);
        free(modules[i].source);
    }
    module_count = 0;
}
