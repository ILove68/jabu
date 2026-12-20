#include "codegen.h"
#include <string.h>

typedef enum {
    TYPE_ERROR,
    TYPE_VOID,
    TYPE_INT,
    TYPE_BOOL,
    TYPE_STR
} Type;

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
} Gen;

static const char *type_name(Type type) {
    switch (type) {
        case TYPE_VOID: return "nothing";
        case TYPE_INT: return "int";
        case TYPE_BOOL: return "bool";
        case TYPE_STR: return "str";
        case TYPE_ERROR: break;
    }
    return "?";
}

static const char *c_type(Type type) {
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

static char name_buffer[2][256];

static const char *text(Token token, int slot) {
    int length = token.length < 255 ? token.length : 255;
    memcpy(name_buffer[slot], token.start, (size_t)length);
    name_buffer[slot][length] = '\0';
    return name_buffer[slot];
}

static Type type_from_token(Gen *gen, Token token) {
    if (token_is(token, "int")) return TYPE_INT;
    if (token_is(token, "bool")) return TYPE_BOOL;
    if (token_is(token, "str")) return TYPE_STR;
    error(gen, token.line, "unknown type '%s'%s", text(token, 0), "");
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

static void declare(Gen *gen, Token name, Type type, int is_var) {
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

static Type check_expr(Gen *gen, const Expr *expr);

static const char *str_fields[] = { "length", "bytes" };
static const char *str_methods[] = { "upper", "lower", "trim", "has" };

static int is_one_of(Token name, const char **list, int count) {
    for (int i = 0; i < count; i++) {
        if (token_is(name, list[i])) return 1;
    }
    return 0;
}

static Type check_field(Gen *gen, const Expr *expr) {
    Type object = check_expr(gen, expr->left);
    if (object == TYPE_ERROR) return TYPE_ERROR;
    Token name = expr->token;

    if (object != TYPE_STR) {
        error(gen, name.line, "%s has no '%s'", type_name(object), text(name, 0));
        return TYPE_ERROR;
    }
    if (is_one_of(name, str_fields, 2)) return TYPE_INT;
    if (is_one_of(name, str_methods, 4)) {
        error(gen, name.line, "'%s' is a function, call it with %s()", text(name, 0), text(name, 1));
        return TYPE_ERROR;
    }
    error(gen, name.line, "str has no '%s'%s", text(name, 0), "");
    return TYPE_ERROR;
}

static Type check_method(Gen *gen, const Expr *expr) {
    const Expr *field = expr->left;
    Token name = field->token;
    Type object = check_expr(gen, field->left);
    if (object == TYPE_ERROR) return TYPE_ERROR;

    if (object != TYPE_STR) {
        error(gen, name.line, "%s has no '%s'", type_name(object), text(name, 0));
        return TYPE_ERROR;
    }
    if (is_one_of(name, str_fields, 2)) {
        error(gen, name.line, "'%s' is not a function, use it without ()%s", text(name, 0), "");
        return TYPE_ERROR;
    }
    if (!is_one_of(name, str_methods, 4)) {
        error(gen, name.line, "str has no '%s'%s", text(name, 0), "");
        return TYPE_ERROR;
    }

    int wanted = token_is(name, "has") ? 1 : 0;
    if (expr->arg_count != wanted) {
        error(gen, name.line, "'%s' expects %s", text(name, 0), wanted ? "1 value" : "no values");
        return TYPE_ERROR;
    }
    if (wanted) {
        Type arg = check_expr(gen, expr->args[0]);
        if (arg != TYPE_ERROR && arg != TYPE_STR) {
            error(gen, name.line, "expected str but got %s%s", type_name(arg), "");
        }
        return TYPE_BOOL;
    }
    return TYPE_STR;
}

static Type check_call(Gen *gen, const Expr *expr) {
    int line = expr->token.line;
    Token name = expr->left->token;

    if (expr->left->kind == EXPR_FIELD) {
        return check_method(gen, expr);
    }
    if (expr->left->kind != EXPR_NAME) {
        error(gen, line, "only functions can be called%s%s", "", "");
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
        return type == TYPE_ERROR ? TYPE_ERROR : TYPE_VOID;
    }

    const FnDecl *fn = find_fn(gen, name);
    if (fn == NULL) {
        error(gen, line, "unknown function '%s'%s", text(name, 0), "");
        return TYPE_ERROR;
    }
    if (fn->param_count != expr->arg_count) {
        char detail[64];
        snprintf(detail, sizeof(detail), "%d value%s but got %d", fn->param_count,
                 fn->param_count == 1 ? "" : "s", expr->arg_count);
        error(gen, line, "'%s' expects %s", text(name, 0), detail);
        return TYPE_ERROR;
    }
    for (int i = 0; i < expr->arg_count; i++) {
        Type given = check_expr(gen, expr->args[i]);
        Type wanted = type_from_token(gen, fn->params[i].type);
        if (given != TYPE_ERROR && wanted != TYPE_ERROR && given != wanted) {
            error(gen, line, "expected %s but got %s", type_name(wanted), type_name(given));
        }
    }
    return fn->has_return_type ? type_from_token(gen, fn->return_type) : TYPE_VOID;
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
            if (local == NULL) {
                error(gen, line, "unknown name '%s'%s", text(expr->token, 0), "");
                return TYPE_ERROR;
            }
            return local->type;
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
                case TOKEN_EQUAL_EQUAL:
                case TOKEN_BANG_EQUAL:
                    if (left != right) {
                        error(gen, line, "cannot compare %s with %s", type_name(left), type_name(right));
                        return TYPE_ERROR;
                    }
                    return TYPE_BOOL;
                case TOKEN_LESS:
                case TOKEN_LESS_EQUAL:
                case TOKEN_GREATER:
                case TOKEN_GREATER_EQUAL:
                    if (left != TYPE_INT || right != TYPE_INT) {
                        error(gen, line, "can only compare numbers, got %s and %s", type_name(left), type_name(right));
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

        case EXPR_INTERP: {
            Type result = TYPE_STR;
            for (int i = 0; i < expr->arg_count; i++) {
                Type part = check_expr(gen, expr->args[i]);
                if (part == TYPE_VOID) {
                    error(gen, line, "this has no value to put in the text%s%s", "", "");
                    result = TYPE_ERROR;
                } else if (part == TYPE_ERROR) {
                    result = TYPE_ERROR;
                }
            }
            return result;
        }
    }
    return TYPE_ERROR;
}

static void emit_expr(Gen *gen, const Expr *expr);

static void emit_call(Gen *gen, const Expr *expr) {
    Token name = expr->left->token;

    if (expr->left->kind == EXPR_FIELD) {
        fprintf(gen->out, "jabu_str_%s(", text(name, 0));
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
        fprintf(gen->out, "jabu_print_%s(", type_name(check_expr(gen, arg)));
        emit_expr(gen, arg);
        fprintf(gen->out, ")");
        return;
    }

    fprintf(gen->out, "f_%s(", text(name, 0));
    for (int i = 0; i < expr->arg_count; i++) {
        if (i > 0) fprintf(gen->out, ", ");
        emit_expr(gen, expr->args[i]);
    }
    fprintf(gen->out, ")");
}

static void emit_expr(Gen *gen, const Expr *expr) {
    switch (expr->kind) {
        case EXPR_INT:
            fprintf(gen->out, "INT64_C(%.*s)", expr->token.length, expr->token.start);
            break;
        case EXPR_STRING:
            if (expr->is_piece) {
                fprintf(gen->out, "\"%.*s\"", expr->token.length, expr->token.start);
            } else {
                fprintf(gen->out, "%.*s", expr->token.length, expr->token.start);
            }
            break;
        case EXPR_BOOL:
            fprintf(gen->out, "%.*s", expr->token.length, expr->token.start);
            break;
        case EXPR_FIELD:
            fprintf(gen->out, "jabu_str_%s(", text(expr->token, 0));
            emit_expr(gen, expr->left);
            fprintf(gen->out, ")");
            break;
        case EXPR_INTERP:
            fprintf(gen->out, "jabu_concat_n(%d", expr->arg_count);
            for (int i = 0; i < expr->arg_count; i++) {
                const Expr *part = expr->args[i];
                Type type = check_expr(gen, part);
                fprintf(gen->out, ", ");
                if (type == TYPE_INT) {
                    fprintf(gen->out, "jabu_int_str(");
                    emit_expr(gen, part);
                    fprintf(gen->out, ")");
                } else if (type == TYPE_BOOL) {
                    fprintf(gen->out, "jabu_bool_str(");
                    emit_expr(gen, part);
                    fprintf(gen->out, ")");
                } else {
                    emit_expr(gen, part);
                }
            }
            fprintf(gen->out, ")");
            break;
        case EXPR_NAME:
            fprintf(gen->out, "v_%s", text(expr->token, 0));
            break;
        case EXPR_UNARY:
            fprintf(gen->out, expr->token.kind == TOKEN_MINUS ? "jabu_neg(" : "(!");
            emit_expr(gen, expr->right);
            fprintf(gen->out, ")");
            break;
        case EXPR_BINARY: {
            const char *helper = NULL;
            switch (expr->token.kind) {
                case TOKEN_PLUS: helper = check_expr(gen, expr->left) == TYPE_STR ? "jabu_concat" : "jabu_add"; break;
                case TOKEN_MINUS: helper = "jabu_sub"; break;
                case TOKEN_STAR: helper = "jabu_mul"; break;
                case TOKEN_SLASH: helper = "jabu_div"; break;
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

static void emit_stmt(Gen *gen, const Stmt *stmt) {
    switch (stmt->kind) {
        case STMT_LET: {
            Type type = check_expr(gen, stmt->value);
            if (type == TYPE_VOID) {
                error(gen, stmt->line, "'%s' has no value to store%s", text(stmt->name, 0), "");
                type = TYPE_ERROR;
            }
            if (stmt->has_type) {
                Type declared = type_from_token(gen, stmt->type);
                if (type != TYPE_ERROR && declared != TYPE_ERROR && type != declared) {
                    error(gen, stmt->line, "expected %s but got %s", type_name(declared), type_name(type));
                }
                type = declared;
            }
            indent(gen);
            fprintf(gen->out, "%s%s v_%s = ", c_type(type), stmt->is_var ? "" : " const", text(stmt->name, 1));
            emit_expr(gen, stmt->value);
            fprintf(gen->out, ";\n");
            declare(gen, stmt->name, type, stmt->is_var);
            break;
        }

        case STMT_ASSIGN: {
            Local *local = find_local(gen, stmt->name);
            Type type = check_expr(gen, stmt->value);
            if (local == NULL) {
                error(gen, stmt->line, "unknown name '%s'%s", text(stmt->name, 0), "");
            } else if (!local->is_var) {
                error(gen, stmt->line, "'%s' cannot change, declare it with 'var' instead of 'let'%s", text(stmt->name, 0), "");
            } else if (type != TYPE_ERROR && local->type != TYPE_ERROR && type != local->type) {
                error(gen, stmt->line, "expected %s but got %s", type_name(local->type), type_name(type));
            }
            indent(gen);
            fprintf(gen->out, "v_%s = ", text(stmt->name, 1));
            emit_expr(gen, stmt->value);
            fprintf(gen->out, ";\n");
            break;
        }

        case STMT_EXPR:
            check_expr(gen, stmt->value);
            indent(gen);
            emit_expr(gen, stmt->value);
            fprintf(gen->out, ";\n");
            break;

        case STMT_RETURN: {
            Type type = stmt->value != NULL ? check_expr(gen, stmt->value) : TYPE_VOID;
            if (type != TYPE_ERROR && gen->return_type != TYPE_ERROR && type != gen->return_type) {
                error(gen, stmt->line, "this function returns %s but got %s", type_name(gen->return_type), type_name(type));
            }
            indent(gen);
            if (stmt->value != NULL) {
                fprintf(gen->out, "return ");
                emit_expr(gen, stmt->value);
                fprintf(gen->out, ";\n");
            } else {
                fprintf(gen->out, "return;\n");
            }
            break;
        }

        case STMT_IF: {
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
    Type ret = fn->has_return_type ? type_from_token(gen, fn->return_type) : TYPE_VOID;
    fprintf(gen->out, "static %s f_%s(", c_type(ret), text(fn->name, 0));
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
    "#include <stdarg.h>\n",
    "#include <stdbool.h>\n",
    "#include <stdint.h>\n",
    "#include <stdio.h>\n",
    "#include <stdlib.h>\n",
    "#include <string.h>\n",
    "\n",
    "static inline void jabu_panic(const char *message) {\n",
    "    fflush(stdout);\n",
    "    fprintf(stderr, \"panic: %s\\n\", message);\n",
    "    exit(101);\n",
    "}\n",
    "static inline int64_t jabu_add(int64_t a, int64_t b) { int64_t r; if (__builtin_add_overflow(a, b, &r)) jabu_panic(\"number too big (overflow)\"); return r; }\n",
    "static inline int64_t jabu_sub(int64_t a, int64_t b) { int64_t r; if (__builtin_sub_overflow(a, b, &r)) jabu_panic(\"number too big (overflow)\"); return r; }\n",
    "static inline int64_t jabu_mul(int64_t a, int64_t b) { int64_t r; if (__builtin_mul_overflow(a, b, &r)) jabu_panic(\"number too big (overflow)\"); return r; }\n",
    "static inline int64_t jabu_div(int64_t a, int64_t b) { if (b == 0) jabu_panic(\"division by zero\"); if (a == INT64_MIN && b == -1) jabu_panic(\"number too big (overflow)\"); return a / b; }\n",
    "static inline int64_t jabu_neg(int64_t a) { if (a == INT64_MIN) jabu_panic(\"number too big (overflow)\"); return -a; }\n",
    "static inline void jabu_write_int(int64_t v) { printf(\"%lld\", (long long)v); }\n",
    "static inline void jabu_write_bool(bool v) { fputs(v ? \"true\" : \"false\", stdout); }\n",
    "static inline void jabu_write_str(const char *v) { fputs(v, stdout); }\n",
    "static inline void jabu_print_int(int64_t v) { jabu_write_int(v); putchar('\\n'); }\n",
    "static inline void jabu_print_bool(bool v) { jabu_write_bool(v); putchar('\\n'); }\n",
    "static inline void jabu_print_str(const char *v) { jabu_write_str(v); putchar('\\n'); }\n",
    "static inline char *jabu_alloc(size_t size) { char *p = malloc(size); if (p == NULL) jabu_panic(\"out of memory\"); return p; }\n",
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
    "static inline const char *jabu_int_str(int64_t v) { char *s = jabu_alloc(24); snprintf(s, 24, \"%lld\", (long long)v); return s; }\n",
    "static inline const char *jabu_bool_str(bool v) { return v ? \"true\" : \"false\"; }\n",
    "static inline const char *jabu_input(const char *prompt) {\n",
    "    fputs(prompt, stdout);\n",
    "    fflush(stdout);\n",
    "    size_t size = 64, length = 0;\n",
    "    char *line = jabu_alloc(size);\n",
    "    int c;\n",
    "    while ((c = getchar()) != EOF && c != '\\n') {\n",
    "        if (length + 1 >= size) { size *= 2; char *bigger = realloc(line, size); if (bigger == NULL) jabu_panic(\"out of memory\"); line = bigger; }\n",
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

int codegen_c(const Program *program, const char *path, FILE *out) {
    Gen gen;
    memset(&gen, 0, sizeof(gen));
    gen.program = program;
    gen.path = path;
    gen.out = out;

    const FnDecl *main_fn = NULL;
    for (int i = 0; i < program->fn_count; i++) {
        const FnDecl *fn = &program->fns[i];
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

    if (main_fn == NULL) {
        error(&gen, 1, "the program needs a 'fn main()'%s%s", "", "");
        return 0;
    }
    if (main_fn->param_count > 0 || main_fn->has_return_type) {
        error(&gen, main_fn->name.line, "'main' takes no values and returns nothing%s%s", "", "");
    }

    for (int i = 0; runtime[i] != NULL; i++) {
        fputs(runtime[i], out);
    }

    for (int i = 0; i < program->fn_count; i++) {
        emit_signature(&gen, &program->fns[i]);
        fprintf(out, ";\n");
    }
    fprintf(out, "\n");

    for (int i = 0; i < program->fn_count; i++) {
        const FnDecl *fn = &program->fns[i];
        gen.local_count = 0;
        gen.depth = 0;
        gen.return_type = fn->has_return_type ? type_from_token(&gen, fn->return_type) : TYPE_VOID;

        emit_signature(&gen, fn);
        fprintf(out, " {\n");

        begin_scope(&gen);
        for (int p = 0; p < fn->param_count; p++) {
            declare(&gen, fn->params[p].name, type_from_token(&gen, fn->params[p].type), 0);
        }
        gen.depth--;
        emit_block(&gen, &fn->body);
        gen.depth++;

        if (gen.return_type != TYPE_VOID) {
            fprintf(out, "    jabu_panic(\"function '%s' ended without returning a value\");\n", text(fn->name, 0));
        }
        end_scope(&gen);
        fprintf(out, "}\n\n");
    }

    fprintf(out, "int main(void) {\n    f_main();\n    return 0;\n}\n");
    return !gen.had_error;
}
