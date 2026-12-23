#include "parser.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    Lexer lexer;
    Arena *arena;
    const char *path;
    Token current;
    Token previous;
    int had_error;
    int panic;
    int in_text;
    FnDecl *anon;       /* the fn(...) { } written inside expressions; they join the file's functions at the end */
    int anon_count;
    int anon_capacity;
    int web;            /* the file imports jabu/web, so it can have HTML */
    int gave_up;        /* the HTML is broken: what comes after it would only give false errors */
    int html_count;
    int keep_space;     /* inside <pre> or <textarea> */
    int can_hoist;      /* statements can go before the one being read: {if} and {for} in HTML need that */
    Block before;       /* those statements */
    int before_capacity;
    char *js;               /* the "js fn" of the file, as src/web/server.js reads them */
    int js_length;
    int js_capacity;
    Expr **js_users;        /* where they go: each <script server> of the file */
    int js_user_count;
    int js_user_capacity;
} Parser;

static void error_at(Parser *parser, Token token, const char *message) {
    if (parser->panic || parser->gave_up) return;
    parser->panic = 1;
    parser->had_error = 1;

    fprintf(stderr, "%s:%d: error: %s", parser->path, token.line, message);
    if (token.kind == TOKEN_EOF) {
        fprintf(stderr, parser->in_text ? " inside '{}'\n" : " at end of file\n");
    } else {
        fprintf(stderr, " near '%.*s'\n", token.length, token.start);
    }
}

static void advance(Parser *parser) {
    parser->previous = parser->current;
    for (;;) {
        parser->current = lexer_next(&parser->lexer);
        if (parser->current.kind != TOKEN_ERROR) break;
        if ((unsigned char)parser->current.start[0] >= 0x80) {
            /* an emoji or a symbol in a name (letters with accents are fine) */
            if (!parser->panic) {
                parser->had_error = 1;
                fprintf(stderr, "%s:%d: error: '%.*s' can't be in a name: names use letters (with or without accents), numbers and _\n",
                        parser->path, parser->current.line, parser->current.length, parser->current.start);
            }
            parser->panic = 1;
            continue;
        }
        error_at(parser, parser->current, "unexpected character");
    }
}

static int check(Parser *parser, TokenKind kind) {
    return parser->current.kind == kind;
}

static int match(Parser *parser, TokenKind kind) {
    if (!check(parser, kind)) return 0;
    advance(parser);
    return 1;
}

static void expect(Parser *parser, TokenKind kind, const char *message) {
    if (check(parser, kind)) {
        advance(parser);
        return;
    }
    /* fn reply(to: Message): 'to' is a keyword, say so instead of a confusing error */
    Token token = parser->current;
    int word = kind == TOKEN_IDENT && token.length > 0 && token.length < 32 && isalpha((unsigned char)token.start[0]);
    for (int i = 0; word && i < token.length; i++) {
        word = isalpha((unsigned char)token.start[i]) || token.start[i] == '_';
    }
    if (word) {
        char text[160];
        snprintf(text, sizeof(text), "'%.*s' is a word of the Jabu language, so it cannot be a name. Pick another one, like '%.*s_'",
                 token.length, token.start, token.length, token.start);
        if (!parser->panic) {
            parser->had_error = 1;
            fprintf(stderr, "%s:%d: error: %s\n", parser->path, token.line, text);
        }
        advance(parser);   /* use it as the name and go on, so the next errors are real ones */
        return;
    }
    error_at(parser, parser->current, message);
}

static void *grow(Parser *parser, void *items, int count, int *capacity, size_t size) {
    if (count < *capacity) return items;
    int new_capacity = *capacity == 0 ? 4 : *capacity * 2;
    void *bigger = arena_alloc(parser->arena, (size_t)new_capacity * size);
    if (items != NULL) memcpy(bigger, items, (size_t)count * size);
    *capacity = new_capacity;
    return bigger;
}

static Expr *new_expr(Parser *parser, ExprKind kind, Token token) {
    Expr *expr = arena_alloc(parser->arena, sizeof(Expr));
    expr->kind = kind;
    expr->token = token;
    return expr;
}

static Stmt *new_stmt(Parser *parser, StmtKind kind) {
    Stmt *stmt = arena_alloc(parser->arena, sizeof(Stmt));
    stmt->kind = kind;
    stmt->line = parser->previous.line;
    return stmt;
}

static Expr *parse_expr(Parser *parser);

static void add_part(Parser *parser, Expr *interp, int *capacity, Expr *part) {
    interp->args = grow(parser, interp->args, interp->arg_count, capacity, sizeof(Expr *));
    interp->args[interp->arg_count++] = part;
}

static void add_piece(Parser *parser, Expr *interp, int *capacity, Token literal, const char *start, const char *end) {
    if (end <= start) return;
    Token token = { TOKEN_STRING, start, (int)(end - start), literal.line };
    Expr *piece = new_expr(parser, EXPR_STRING, token);
    piece->is_piece = 1;
    add_part(parser, interp, capacity, piece);
}

static Expr *parse_inner(Parser *parser, Token literal, const char *start, const char *end) {
    size_t length = (size_t)(end - start);
    char *copy = arena_alloc(parser->arena, length + 1);
    memcpy(copy, start, length);
    copy[length] = '\0';

    Parser inner;
    memset(&inner, 0, sizeof(inner));
    inner.arena = parser->arena;
    inner.path = parser->path;
    inner.in_text = 1;
    inner.web = parser->web;
    lexer_init(&inner.lexer, copy);
    inner.lexer.line = literal.line;
    advance(&inner);

    Expr *expr;
    if (check(&inner, TOKEN_EOF)) {
        error_at(parser, literal, "empty '{}' in text");
        expr = new_expr(parser, EXPR_STRING, literal);
    } else {
        expr = parse_expr(&inner);
        if (!check(&inner, TOKEN_EOF)) {
            error_at(&inner, inner.current, "unexpected text inside '{}'");
        }
    }

    if (inner.had_error) parser->had_error = 1;
    return expr;
}

/* Moves past an escape at p, including the braces of \u{...}. */
static const char *skip_escape(const char *p, const char *end) {
    if (p + 2 < end && p[1] == 'u' && p[2] == '{') {
        p += 3;
        while (p < end && *p != '}') p++;
        return p < end ? p + 1 : end;
    }
    return p + 2 <= end ? p + 2 : end;
}

/* The escapes text can have: \n \t \r \\ \" \{ \} \e (for terminal colors) and \u{1F600}. */
static int check_escapes(Parser *parser, Token literal, const char *p, const char *end) {
    int depth = 0;
    for (; p < end; p++) {
        if (*p == '{') depth++;
        if (*p == '}' && depth > 0) depth--;
        if (*p != '\\' || depth > 0) continue;
        p++;
        if (p >= end) break;
        if (strchr("ntr\\\"{}e", *p) != NULL) continue;
        if (*p == 'u' && p + 1 < end && p[1] == '{') {
            const char *close = p + 2;
            unsigned long code = 0;
            int digits = 0;
            while (close < end && isxdigit((unsigned char)*close) && digits < 7) {
                code = code * 16 + (unsigned long)(isdigit((unsigned char)*close) ? *close - '0' : (tolower((unsigned char)*close) - 'a' + 10));
                close++;
                digits++;
            }
            if (close < end && *close == '}' && digits > 0 && code <= 0x10FFFF && (code < 0xD800 || code > 0xDFFF)) {
                p = close;
                continue;
            }
            error_at(parser, literal, "bad \\u{...} in text: use 1 to 6 hex digits, like \\u{1F600}");
            return 0;
        }
        char message[80];
        snprintf(message, sizeof(message), "unknown escape '\\%c' in text (write '\\\\' for a backslash)", *p);
        error_at(parser, literal, message);
        return 0;
    }
    return 1;
}

static Expr *parse_string(Parser *parser) {
    Token literal = parser->previous;
    const char *p = literal.start + 1;
    const char *end = literal.start + literal.length - 1;

    if (!check_escapes(parser, literal, p, end)) {
        return new_expr(parser, EXPR_STRING, literal);
    }

    /* Only an unescaped '{' starts a value inside the text. */
    int has_value = 0;
    for (const char *q = p; q < end;) {
        if (*q == '\\') {
            q = skip_escape(q, end);
            continue;
        }
        if (*q == '{') has_value = 1;
        q++;
    }
    if (!has_value) {
        return new_expr(parser, EXPR_STRING, literal);
    }

    Expr *interp = new_expr(parser, EXPR_INTERP, literal);
    int capacity = 0;
    const char *piece = p;

    while (p < end) {
        if (*p == '\\') {
            p = skip_escape(p, end);
            continue;
        }
        if (*p != '{') {
            p++;
            continue;
        }
        /* The matching '}', skipping text in quotes and inner '{}'. */
        const char *close = p + 1;
        int depth = 0;
        while (close < end && (*close != '}' || depth > 0)) {
            if (*close == '"') {
                close++;
                while (close < end && *close != '"') {
                    if (*close == '\\') close++;
                    close++;
                }
            } else if (*close == '{') {
                depth++;
            } else if (*close == '}') {
                depth--;
            }
            if (close < end) close++;
        }
        if (close >= end) {
            error_at(parser, literal, "missing '}' in text");
            return interp;
        }
        add_piece(parser, interp, &capacity, literal, piece, p);
        add_part(parser, interp, &capacity, parse_inner(parser, literal, p + 1, close));
        p = close + 1;
        piece = p;
    }
    add_piece(parser, interp, &capacity, literal, piece, end);
    return interp;
}

static int starts_struct_literal(Parser *parser) {
    Token name = parser->previous;
    if (name.length == 0 || name.start[0] < 'A' || name.start[0] > 'Z') return 0;
    if (!check(parser, TOKEN_LBRACE)) return 0;

    Lexer peek = parser->lexer;
    Token first = lexer_next(&peek);
    if (first.kind == TOKEN_RBRACE) return 1;
    Token second = lexer_next(&peek);
    return first.kind == TOKEN_IDENT && second.kind == TOKEN_COLON;
}

static Expr *parse_struct_literal(Parser *parser) {
    Expr *expr = new_expr(parser, EXPR_STRUCT, parser->previous);
    int capacity = 0;
    int name_capacity = 0;

    expect(parser, TOKEN_LBRACE, "expected '{'");
    while (!check(parser, TOKEN_RBRACE) && !check(parser, TOKEN_EOF)) {
        expect(parser, TOKEN_IDENT, "expected a field name");
        Token name = parser->previous;
        expect(parser, TOKEN_COLON, "expected ':' after the field name");
        Expr *value = parse_expr(parser);

        expr->names = grow(parser, expr->names, expr->arg_count, &name_capacity, sizeof(Token));
        expr->names[expr->arg_count] = name;
        expr->args = grow(parser, expr->args, expr->arg_count, &capacity, sizeof(Expr *));
        expr->args[expr->arg_count++] = value;

        if (!match(parser, TOKEN_COMMA)) break;
        if (parser->panic) break;
    }
    expect(parser, TOKEN_RBRACE, "expected '}' after the fields");
    return expr;
}

static Expr *parse_anon_fn(Parser *parser);

/* HTML in the code, with jabu/web: <p class="x">Oi, {nome}</p>
 *
 * It becomes normal code, so the rest of the compiler almost doesn't know about it:
 *
 *   <p>Oi, {nome}</p>            web.raw("<p>Oi, {nome escaped}</p>")
 *   <Card titulo="a">x</Card>    Card(titulo, children), put in order by module.c
 *   {if ...} and {for ...}       statements before this one, that add the pieces to a list:
 *                                var __html1: [str] = []   for x in l { __html1.add("...") }
 *
 * The lexer's position is where the HTML is being read. Code inside {} is read as usual. */

typedef struct {
    Expr *expr;   /* a piece of text... */
    Stmt *stmt;   /* ...or a statement that adds its own */
} HtmlPart;

typedef struct {
    HtmlPart *parts;
    int count;
    int capacity;
    char *text;       /* the fixed HTML being joined, written as the inside of a Jabu string */
    int text_length;
    int text_capacity;
    int has_stmt;
    int has_content;  /* something other than spaces */
    Token list;       /* the name of the list, for when there are statements */
} Html;

static int token_text(Token token, const char *text) {
    return token.length == (int)strlen(text) && memcmp(token.start, text, (size_t)token.length) == 0;
}

/* '<' never starts a value in Jabu, so there it can only be HTML. */
static int starts_html(Parser *parser) {
    if (!check(parser, TOKEN_LESS)) return 0;
    char next = parser->current.start[1];
    return isalpha((unsigned char)next) || next == '>' || next == '!';
}

static void html_error(Parser *parser, int line, const char *format, Token name) {
    if (!parser->panic && !parser->gave_up) {
        char message[300];
        snprintf(message, sizeof(message), format, name.length > 60 ? 60 : name.length, name.start);
        fprintf(stderr, "%s:%d: error: %s\n", parser->path, line, message);
    }
    parser->had_error = 1;
    parser->panic = 1;
    parser->gave_up = 1;
    parser->lexer.current = "";
}

static char html_next(Parser *parser) {
    char c = *parser->lexer.current;
    if (c == '\0') return c;
    if (c == '\n') parser->lexer.line++;
    parser->lexer.current++;
    return c;
}

static int html_at(Parser *parser, const char *text) {
    return strncmp(parser->lexer.current, text, strlen(text)) == 0;
}

static void html_space(Parser *parser) {
    while (*parser->lexer.current != '\0' && isspace((unsigned char)*parser->lexer.current)) html_next(parser);
}

static Html html_start(Parser *parser) {
    Html html;
    memset(&html, 0, sizeof(html));
    char *name = arena_alloc(parser->arena, 32);
    snprintf(name, 32, "__html%d", ++parser->html_count);
    Token token = { TOKEN_IDENT, name, (int)strlen(name), parser->lexer.line };
    html.list = token;
    return html;
}

static void html_byte(Parser *parser, Html *html, char c) {
    html->text = grow(parser, html->text, html->text_length, &html->text_capacity, 1);
    html->text[html->text_length++] = c;
}

static void html_char(Parser *parser, Html *html, char c) {
    if (c == '\\' || c == '"' || c == '{' || c == '}') html_byte(parser, html, '\\');
    html_byte(parser, html, c);
}

static void html_write(Parser *parser, Html *html, const char *text, int length) {
    for (int i = 0; i < length; i++) html_char(parser, html, text[i]);
}

static Expr *html_string(Parser *parser, const char *text, int length) {
    Token token = { TOKEN_STRING, text, length, parser->lexer.line };
    Expr *expr = new_expr(parser, EXPR_STRING, token);
    expr->is_piece = 1;
    return expr;
}

static void html_part(Parser *parser, Html *html, Expr *expr, Stmt *stmt) {
    if (html->text_length > 0) {
        Expr *text = html_string(parser, html->text, html->text_length);
        html->text = NULL;
        html->text_length = html->text_capacity = 0;
        html_part(parser, html, text, NULL);
    }
    if (expr == NULL && stmt == NULL) return;
    html->parts = grow(parser, html->parts, html->count, &html->capacity, sizeof(HtmlPart));
    html->parts[html->count].expr = expr;
    html->parts[html->count++].stmt = stmt;
    if (stmt != NULL) html->has_stmt = 1;
}

static Token html_token(Parser *parser, const char *text) {
    Token token = { TOKEN_IDENT, text, (int)strlen(text), parser->lexer.line };
    return token;
}

static Expr *html_call(Parser *parser, Expr *function, Expr *arg) {
    Expr *call = new_expr(parser, EXPR_CALL, html_token(parser, "("));
    call->left = function;
    call->args = arena_alloc(parser->arena, sizeof(Expr *));
    call->args[0] = arg;
    call->arg_count = 1;
    return call;
}

/* __html1.add(...) and __html1.join(...) */
static Expr *html_list_call(Parser *parser, Token list, const char *method, Expr *arg) {
    Expr *field = new_expr(parser, EXPR_FIELD, html_token(parser, method));
    field->left = new_expr(parser, EXPR_NAME, list);
    return html_call(parser, field, arg);
}

/* The pieces from "from" up to the next statement, as one text. */
static Expr *html_text(Parser *parser, const Html *html, int from, int *next) {
    int end = from;
    while (end < html->count && html->parts[end].expr != NULL) end++;
    *next = end;
    if (end == from) return html_string(parser, "", 0);
    Expr *text = new_expr(parser, EXPR_INTERP, html->parts[from].expr->token);
    int capacity = 0;
    for (int i = from; i < end; i++) add_part(parser, text, &capacity, html->parts[i].expr);
    return text;
}

/* The pieces as statements that add to the list. */
static Block html_statements(Parser *parser, Html *html, Token list) {
    html_part(parser, html, NULL, NULL);
    Block block = { NULL, 0 };
    int capacity = 0;
    for (int i = 0; i < html->count;) {
        Stmt *stmt = html->parts[i].stmt;
        if (stmt == NULL) {
            int line = html->parts[i].expr->token.line;
            Expr *text = html_text(parser, html, i, &i);
            stmt = new_stmt(parser, STMT_EXPR);
            stmt->line = line;
            stmt->value = html_list_call(parser, list, "add", text);
        } else {
            i++;
        }
        block.items = grow(parser, block.items, block.count, &capacity, sizeof(Stmt *));
        block.items[block.count++] = stmt;
    }
    return block;
}

static void html_before(Parser *parser, Stmt *stmt) {
    parser->before.items = grow(parser, parser->before.items, parser->before.count, &parser->before_capacity, sizeof(Stmt *));
    parser->before.items[parser->before.count++] = stmt;
}

/* All the pieces as one web.Html value. */
static Expr *html_finish(Parser *parser, Html *html, int line) {
    html_part(parser, html, NULL, NULL);
    Expr *text;
    if (!html->has_stmt) {
        int end;
        text = html_text(parser, html, 0, &end);
    } else {
        if (!parser->can_hoist) {
            html_error(parser, line, "HTML with {if} or {for} can't be used here: put it in a variable first%.*s", html_token(parser, ""));
        }
        Stmt *start = new_stmt(parser, STMT_LET);
        start->line = line;
        start->is_var = 1;
        start->name = html->list;
        start->type = html_token(parser, "[str]");
        start->has_type = 1;
        start->value = new_expr(parser, EXPR_LIST, html->list);
        html_before(parser, start);
        Block block = html_statements(parser, html, html->list);
        for (int i = 0; i < block.count; i++) html_before(parser, block.items[i]);
        text = html_list_call(parser, html->list, "join", html_string(parser, "", 0));
    }
    return html_call(parser, new_expr(parser, EXPR_NAME, html_token(parser, "std.web.raw")), text);
}

/* Statements that something inside this HTML needs before it go in the HTML itself, at that point:
   they may use the variables of a {for} around them. */
typedef struct {
    Block before;
    int capacity;
    int can_hoist;
} HtmlHoist;

static HtmlHoist html_hoist(Parser *parser) {
    HtmlHoist saved = { parser->before, parser->before_capacity, parser->can_hoist };
    parser->before.items = NULL;
    parser->before.count = 0;
    parser->before_capacity = 0;
    parser->can_hoist = 1;
    return saved;
}

static void html_hoist_end(Parser *parser, HtmlHoist saved, Html *html) {
    Block block = parser->before;
    parser->before = saved.before;
    parser->before_capacity = saved.capacity;
    parser->can_hoist = saved.can_hoist;
    for (int i = 0; i < block.count; i++) html_part(parser, html, NULL, block.items[i]);
}

/* The '}' that ends code. The lexer stops right after it, where the HTML goes on. */
static void html_code_end(Parser *parser) {
    if (check(parser, TOKEN_RBRACE)) return;
    error_at(parser, parser->current, "expected '}' after the value in the HTML");
    parser->gave_up = 1;
    parser->lexer.current = "";
}

/* The value of {value}, with the lexer after the '{'. */
static Expr *html_code(Parser *parser, Html *html) {
    int line = parser->lexer.line;
    advance(parser);
    if (check(parser, TOKEN_RBRACE)) {
        html_error(parser, line, "empty '{}' in the HTML (for the character, write &#123;)%.*s", html_token(parser, ""));
        return html_string(parser, "", 0);
    }
    HtmlHoist saved = html_hoist(parser);
    Expr *value = parse_expr(parser);
    html_hoist_end(parser, saved, html);
    html_code_end(parser);
    return value;
}

static Expr *html_value(Parser *parser, Expr *value, HtmlPlace place, Token name) {
    Token at = value->token;
    Expr *expr = new_expr(parser, EXPR_HTML, at);
    expr->left = value;
    expr->html = place;
    expr->name = name;
    return expr;
}

static int one_of(Token name, const char *const *list) {
    for (int i = 0; list[i] != NULL; i++) {
        if (token_text(name, list[i])) return 1;
    }
    return 0;
}

static int html_is_url(Token name) {
    static const char *const urls[] = { "href", "src", "action", "formaction", "poster", "data", "xlink:href", "hx-get", "hx-post",
                                        "hx-put", "hx-patch", "hx-delete", NULL };
    return one_of(name, urls);
}

static int html_is_void(Token name) {
    static const char *const names[] = { "area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source",
                                         "track", "wbr", NULL };
    return one_of(name, names);
}

static int html_name_char(char c) {
    return c != '\0' && !isspace((unsigned char)c) && strchr("<>/={}\"'", c) == NULL;
}

static Token html_name(Parser *parser) {
    Token name = { TOKEN_IDENT, parser->lexer.current, 0, parser->lexer.line };
    while (html_name_char(*parser->lexer.current)) html_next(parser);
    name.length = (int)(parser->lexer.current - name.start);
    return name;
}

/* The word after a '{' ("if", "for", "else", "/if", "/for"), or an empty one when it is a value. */
static Token html_keyword(Parser *parser) {
    static const char *const words[] = { "if", "for", "else", "/if", "/for", NULL };
    const char *p = parser->lexer.current;
    Token word = { TOKEN_IDENT, p, 0, parser->lexer.line };
    if (*p != '{') return word;
    p++;
    while (*p == ' ') p++;
    word.start = p;
    if (*p == '/') p++;
    while (isalnum((unsigned char)*p) || *p == '_') p++;
    word.length = (int)(p - word.start);
    if (!one_of(word, words)) word.length = 0;
    return word;
}

static void html_nodes(Parser *parser, Html *html);

/* JavaScript */

/* 1 when a '/' at p starts a regular expression, and not a division: it depends on what comes before. */
static int js_is_regex(const char *start, const char *p) {
    while (p > start && isspace((unsigned char)p[-1])) p--;
    if (p == start) return 1;
    char c = p[-1];
    if (strchr("(,=:[!&|?{};+-*%<>~^", c) != NULL) return 1;
    return p - start >= 6 && memcmp(p - 6, "return", 6) == 0;
}

/* The end of the JavaScript that starts at p: where the bracket "close" that isn't part of it is.
   Strings, comments and regular expressions may have brackets that don't count. NULL when it never ends. */
static const char *js_end(const char *p, char close) {
    const char *start = p;
    int depth = 0;
    for (; *p != '\0'; p++) {
        char c = *p;
        if (c == '"' || c == '\'') {
            for (p++; *p != c; p++) {
                if (*p == '\\') p++;
                if (*p == '\0' || *p == '\n') return NULL;
            }
        } else if (c == '`') {
            for (p++; *p != '`'; p++) {
                if (*p == '\\') p++;
                if (*p == '$' && p[1] == '{') {
                    p = js_end(p + 2, '}');
                    if (p == NULL) return NULL;
                }
                if (*p == '\0') return NULL;
            }
        } else if (c == '/' && p[1] == '/') {
            while (p[1] != '\0' && p[1] != '\n') p++;
        } else if (c == '/' && p[1] == '*') {
            p = strstr(p + 2, "*/");
            if (p == NULL) return NULL;
            p++;
        } else if (c == '/' && js_is_regex(start, p)) {
            int in_class = 0;
            for (p++; *p != '/' || in_class; p++) {
                if (*p == '[') in_class = 1;
                if (*p == ']') in_class = 0;
                if (*p == '\\') p++;
                if (*p == '\0' || *p == '\n') return NULL;
            }
        } else if (depth == 0 && c == close) {
            return p;
        } else if (c == '(' || c == '[' || c == '{') {
            depth++;
        } else if (c == ')' || c == ']' || c == '}') {
            if (depth-- == 0) return NULL;
        }
    }
    return NULL;
}

/* Moves the lexer to p, counting the lines. */
static void html_go(Parser *parser, const char *p) {
    while (parser->lexer.current < p) html_next(parser);
}

/* {js: total * 2}: a value the browser keeps up to date */
static void html_js_value(Parser *parser, Html *html) {
    int line = parser->lexer.line;
    html_go(parser, parser->lexer.current + 4);
    const char *end = js_end(parser->lexer.current, '}');
    if (end == NULL) {
        html_error(parser, line, "this {js: ...} is missing its '}'%.*s", html_token(parser, ""));
        return;
    }
    html_write(parser, html, "<span js-text=\"", 15);
    while (isspace((unsigned char)*parser->lexer.current)) html_next(parser);
    while (parser->lexer.current < end) {
        char c = html_next(parser);
        const char *escaped = c == '"' ? "&quot;" : c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : NULL;
        if (escaped != NULL) html_write(parser, html, escaped, (int)strlen(escaped));
        else html_char(parser, html, c);
    }
    html_next(parser);
    html_write(parser, html, "\"></span>", 9);
}

/* The HTML inside {if} or {for}, as the body of the statement. */
static Block html_body(Parser *parser, Token list) {
    Html html = html_start(parser);
    html.list = list;
    html_nodes(parser, &html);
    return html_statements(parser, &html, list);
}

/* {/if} or {/for} */
static void html_block_end(Parser *parser, Token word, const char *wanted, int line) {
    if (!token_text(word, wanted)) {
        html_error(parser, line, "this {%.*s} is never closed, or something inside it isn't", html_token(parser, wanted + 1));
        return;
    }
    parser->lexer.current = word.start + word.length;
    advance(parser);
    html_code_end(parser);
}

/* {if cond} ... {else if cond} ... {else} ... {/if}, with the lexer after the "if". */
static Stmt *html_if(Parser *parser, Html *html, Token list, int line) {
    Stmt *stmt = new_stmt(parser, STMT_IF);
    stmt->line = parser->lexer.line;
    advance(parser);
    if (match(parser, TOKEN_LET)) {
        expect(parser, TOKEN_IDENT, "expected a name after 'if let'");
        stmt->name = parser->previous;
        stmt->is_let = 1;
        expect(parser, TOKEN_EQUAL, "expected '=' after the name");
    }
    HtmlHoist saved = html_hoist(parser);
    if (html == NULL) parser->can_hoist = 0;   /* {else if}: only runs when the first is false */
    stmt->value = parse_expr(parser);
    if (html != NULL) {
        html_hoist_end(parser, saved, html);
    } else {
        parser->before = saved.before;
        parser->before_capacity = saved.capacity;
        parser->can_hoist = saved.can_hoist;
    }
    html_code_end(parser);
    stmt->body = html_body(parser, list);

    Token word = html_keyword(parser);
    if (!token_text(word, "else")) {
        html_block_end(parser, word, "/if", line);
        return stmt;
    }
    stmt->has_else = 1;
    parser->lexer.current = word.start + word.length;
    html_space(parser);
    if (html_at(parser, "if") && !html_name_char(parser->lexer.current[2])) {
        parser->lexer.current += 2;
        stmt->else_body.items = arena_alloc(parser->arena, sizeof(Stmt *));
        stmt->else_body.items[0] = html_if(parser, NULL, list, line);
        stmt->else_body.count = 1;
        return stmt;
    }
    advance(parser);
    html_code_end(parser);
    stmt->else_body = html_body(parser, list);
    html_block_end(parser, html_keyword(parser), "/if", line);
    return stmt;
}

/* {for item in items} ... {/for}, with the lexer after the "for". */
static Stmt *html_for(Parser *parser, Html *html, Token list, int line) {
    Stmt *stmt = new_stmt(parser, STMT_FOR);
    stmt->line = line;
    advance(parser);
    expect(parser, TOKEN_IDENT, "expected a name after 'for'");
    stmt->name = parser->previous;
    if (match(parser, TOKEN_COMMA)) {
        expect(parser, TOKEN_IDENT, "expected a second name after ','");
        stmt->second = parser->previous;
        stmt->has_second = 1;
    }
    expect(parser, TOKEN_IN, "expected 'in'");
    HtmlHoist saved = html_hoist(parser);
    stmt->from = parse_expr(parser);
    if (match(parser, TOKEN_TO)) stmt->to = parse_expr(parser);
    html_hoist_end(parser, saved, html);
    html_code_end(parser);
    stmt->body = html_body(parser, list);
    html_block_end(parser, html_keyword(parser), "/for", line);
    return stmt;
}

/* The text of "...", where {value} works, or '...', where it doesn't: for JSON and JavaScript.
   Gives the pieces, not escaped. */
static Html html_quoted(Parser *parser, Token name, int literal, Html *outer) {
    Html text = html_start(parser);
    int line = parser->lexer.line;
    char quote = html_next(parser);
    while (*parser->lexer.current != quote) {
        if (*parser->lexer.current == '\0') {
            html_error(parser, line, "the value of '%.*s' is missing its closing quote", name);
            break;
        }
        if (*parser->lexer.current == '{' && quote == '"' && !literal) {
            html_next(parser);
            Expr *value = html_code(parser, outer);
            html_part(parser, &text, value, NULL);
            continue;
        }
        html_char(parser, &text, html_next(parser));
    }
    html_next(parser);
    html_part(parser, &text, NULL, NULL);
    return text;
}

static int html_only_text(const Html *text) {
    return text->count == 0 || (text->count == 1 && text->parts[0].expr->kind == EXPR_STRING && text->parts[0].expr->is_piece);
}

/* One attribute of a normal element, written in html. */
static void html_attribute(Parser *parser, Html *html, Token name) {
    /* onclick="...", and the :class="..." and @click="..." of the parts with <script server> */
    int is_event = (name.length > 2 && name.start[0] == 'o' && name.start[1] == 'n') || name.start[0] == ':' || name.start[0] == '@';
    if (*parser->lexer.current != '=') {
        html_char(parser, html, ' ');
        html_write(parser, html, name.start, name.length);
        return;
    }
    html_next(parser);
    html_space(parser);
    char c = *parser->lexer.current;

    if (c == '{') {
        if (is_event) {
            html_error(parser, name.line, "'%.*s' is JavaScript, so a Jabu {value} can't go in it: put the value in a data- attribute, or pass it to <script server>", name);
            return;
        }
        html_next(parser);
        Expr *value = html_code(parser, html);
        html_part(parser, html, html_value(parser, value, html_is_url(name) ? HTML_URL : HTML_ATTRIBUTE, name), NULL);
        return;
    }
    if (c != '"' && c != '\'') {
        html_error(parser, name.line, "the value of '%.*s' needs quotes or {}", name);
        return;
    }

    Html text = html_quoted(parser, name, is_event, html);
    if (html_is_url(name) && !html_only_text(&text)) {
        /* href="{base}/users": the whole address is checked */
        int end;
        html_part(parser, html, html_value(parser, html_text(parser, &text, 0, &end), HTML_URL, name), NULL);
        return;
    }
    html_char(parser, html, ' ');
    html_write(parser, html, name.start, name.length);
    html_char(parser, html, '=');
    html_char(parser, html, c);
    for (int i = 0; i < text.count; i++) {
        Expr *piece = text.parts[i].expr;
        if (piece->kind == EXPR_STRING && piece->is_piece) {
            for (int b = 0; b < piece->token.length; b++) html_byte(parser, html, piece->token.start[b]);   /* already written for a string */
        } else {
            html_part(parser, html, html_value(parser, piece, HTML_INSIDE, name), NULL);
        }
    }
    html_char(parser, html, c);
}

/* The end of an opening tag: 1 for ">", 2 for "/>", 0 when there is an attribute first. */
static int html_tag_end(Parser *parser, Token tag) {
    html_space(parser);
    if (html_at(parser, "/>")) {
        parser->lexer.current += 2;
        return 2;
    }
    if (*parser->lexer.current == '>') {
        parser->lexer.current++;
        return 1;
    }
    if (!html_name_char(*parser->lexer.current)) {
        html_error(parser, tag.line, "the tag <%.*s is not finished: expected an attribute or '>'", tag);
        return 2;
    }
    return 0;
}

static void html_close(Parser *parser, Token tag) {
    int line = parser->lexer.line;
    if (html_at(parser, "</")) {
        parser->lexer.current += 2;
        Token name = html_name(parser);
        html_space(parser);
        if (name.length == tag.length && memcmp(name.start, tag.start, (size_t)tag.length) == 0 && *parser->lexer.current == '>') {
            parser->lexer.current++;
            return;
        }
        char format[200];
        snprintf(format, sizeof(format), "expected </%%.*s> to close the tag of line %d", tag.line);
        html_error(parser, line, format, tag);
        return;
    }
    html_error(parser, tag.line, "the tag <%.*s> is never closed, or a {if} or {for} inside it isn't", tag);
}

/* <Card titulo="a">...</Card> calls Card. module.c puts the props in the order of its parameters. */
static void html_component(Parser *parser, Html *html, Token tag) {
    Expr *call = new_expr(parser, EXPR_CALL, tag);
    const char *dot = memchr(tag.start, '.', (size_t)tag.length);
    Token name = tag;
    if (dot != NULL) {
        name.start = dot + 1;
        name.length = (int)(tag.start + tag.length - name.start);
    }
    call->left = new_expr(parser, dot != NULL ? EXPR_FIELD : EXPR_NAME, name);
    if (dot != NULL) {
        Token module = tag;
        module.length = (int)(dot - tag.start);
        call->left->left = new_expr(parser, EXPR_NAME, module);
    }

    int name_capacity = 0;
    int capacity = 0;
    call->names = grow(parser, NULL, 0, &name_capacity, sizeof(Token));
    int end;
    while ((end = html_tag_end(parser, tag)) == 0) {
        Token prop = html_name(parser);
        Expr *value;
        if (*parser->lexer.current != '=') {
            Token yes = { TOKEN_TRUE, "true", 4, prop.line };
            value = new_expr(parser, EXPR_BOOL, yes);
        } else {
            html_next(parser);
            html_space(parser);
            char c = *parser->lexer.current;
            if (c == '{') {
                html_next(parser);
                value = html_code(parser, html);
            } else if (c == '"' || c == '\'') {
                Html text = html_quoted(parser, prop, 0, html);
                int last;
                value = html_text(parser, &text, 0, &last);
            } else {
                html_error(parser, prop.line, "the value of '%.*s' needs quotes or {}", prop);
                return;
            }
        }
        call->names = grow(parser, call->names, call->arg_count, &name_capacity, sizeof(Token));
        call->names[call->arg_count] = prop;
        call->args = grow(parser, call->args, call->arg_count, &capacity, sizeof(Expr *));
        call->args[call->arg_count++] = value;
    }

    if (end == 1) {
        HtmlHoist saved = html_hoist(parser);
        Html inside = html_start(parser);
        html_nodes(parser, &inside);
        html_close(parser, tag);
        Expr *children = inside.has_content ? html_finish(parser, &inside, tag.line) : NULL;
        html_hoist_end(parser, saved, html);
        if (children != NULL) {
            call->names = grow(parser, call->names, call->arg_count, &name_capacity, sizeof(Token));
            call->names[call->arg_count] = html_token(parser, "children");
            call->names[call->arg_count].line = tag.line;
            call->args = grow(parser, call->args, call->arg_count, &capacity, sizeof(Expr *));
            call->args[call->arg_count++] = children;
        }
    }
    html_part(parser, html, html_value(parser, call, HTML_CONTENT, tag), NULL);
}

/* Whether <script server> comes next: it must be the first thing inside the element. */
static int html_server_next(Parser *parser) {
    const char *p = parser->lexer.current;
    for (;;) {
        while (isspace((unsigned char)*p)) p++;
        if (strncmp(p, "<!--", 4) != 0) break;
        p = strstr(p, "-->");
        if (p == NULL) return 0;
        p += 3;
    }
    if (strncmp(p, "<script", 7) != 0 || !isspace((unsigned char)p[7])) return 0;
    p += 7;
    while (isspace((unsigned char)*p)) p++;
    return strncmp(p, "server", 6) == 0 && !html_name_char(p[6]);
}

static Expr *html_line(Parser *parser, int line) {
    char *digits = arena_alloc(parser->arena, 16);
    snprintf(digits, 16, "%d", line);
    Token token = { TOKEN_INT, digits, (int)strlen(digits), line };
    return new_expr(parser, EXPR_INT, token);
}

/* A text for a string of the program, with what a Jabu string needs escaped. */
static Expr *html_escaped(Parser *parser, const char *text, int length) {
    Html escaped = html_start(parser);
    html_write(parser, &escaped, text, length);
    return html_string(parser, escaped.text != NULL ? escaped.text : "", escaped.text_length);
}

/* <script server total={x}> return { total } </script>: the arguments of webjs.island, except the HTML. */
static Expr *html_server(Parser *parser, Html *html) {
    while (html_at(parser, "<script") == 0) {
        if (html_at(parser, "<!--")) html_go(parser, strstr(parser->lexer.current, "-->") + 3);
        else html_next(parser);
    }
    html_next(parser);
    Token tag = html_name(parser);
    html_space(parser);
    html_name(parser);   /* server */

    Expr *data = new_expr(parser, EXPR_INTERP, tag);
    int capacity = 0;
    Html names = html_start(parser);
    int end;
    while ((end = html_tag_end(parser, tag)) == 0) {
        Token name = html_name(parser);
        for (int i = 0; i < name.length; i++) {
            char c = name.start[i];
            if (!isalnum((unsigned char)c) && c != '_') {
                html_error(parser, name.line, "'%.*s' can't be a name in JavaScript: use letters, numbers and _", name);
                return NULL;
            }
        }
        Expr *value;
        if (*parser->lexer.current != '=') {
            Token yes = { TOKEN_TRUE, "true", 4, name.line };
            value = new_expr(parser, EXPR_BOOL, yes);
        } else {
            html_next(parser);
            html_space(parser);
            char c = *parser->lexer.current;
            if (c == '{') {
                html_next(parser);
                value = html_code(parser, html);
            } else if (c == '"' || c == '\'') {
                Html text = html_quoted(parser, name, 0, html);
                int last;
                value = html_text(parser, &text, 0, &last);
            } else {
                html_error(parser, name.line, "the value of '%.*s' needs quotes or {}", name);
                return NULL;
            }
        }
        Html key = html_start(parser);
        html_write(parser, &key, names.text_length == 0 ? "{\"" : ",\"", 2);
        html_write(parser, &key, name.start, name.length);
        html_write(parser, &key, "\":", 2);
        add_part(parser, data, &capacity, html_string(parser, key.text, key.text_length));
        add_part(parser, data, &capacity, html_value(parser, value, HTML_JSON, name));
        if (names.text_length > 0) html_char(parser, &names, ',');
        html_write(parser, &names, name.start, name.length);
    }
    add_part(parser, data, &capacity, html_escaped(parser, names.text_length == 0 ? "{}" : "}", names.text_length == 0 ? 2 : 1));

    int line = parser->lexer.line;
    const char *start = parser->lexer.current;
    const char *close = end == 1 ? strstr(start, "</script") : NULL;
    if (close == NULL) {
        html_error(parser, tag.line, "this <%.*s server> is never closed", tag);
        return NULL;
    }
    html_go(parser, close);
    html_close(parser, tag);

    Token webjs = html_token(parser, "std.webjs.island");
    webjs.line = tag.line;
    Expr *call = new_expr(parser, EXPR_CALL, webjs);
    call->left = new_expr(parser, EXPR_NAME, webjs);
    call->arg_count = 7;
    call->args = arena_alloc(parser->arena, sizeof(Expr *) * 7);
    call->args[1] = html_escaped(parser, start, (int)(close - start));
    call->args[2] = html_string(parser, names.text != NULL ? names.text : "", names.text_length);
    call->args[3] = data;
    call->args[4] = html_string(parser, "", 0);   /* the js fn, known at the end of the file */
    call->args[5] = html_escaped(parser, parser->path, (int)strlen(parser->path));
    call->args[6] = html_line(parser, line);
    parser->js_users = grow(parser, parser->js_users, parser->js_user_count, &parser->js_user_capacity, sizeof(Expr *));
    parser->js_users[parser->js_user_count++] = call->args[4];
    return call;
}

/* js fn nome(a, b) { ... }: a function in JavaScript, that runs in the browser. With the lexer after "js fn". */
static void parse_js_fn(Parser *parser) {
    int line = parser->current.line;
    if (!parser->web) {
        html_error(parser, line, "'js fn' needs 'import jabu/web' at the top of the file%.*s", html_token(parser, ""));
        return;
    }
    if (!check(parser, TOKEN_IDENT)) {
        error_at(parser, parser->current, "expected a function name after 'js fn'");
        return;
    }
    Token name = parser->current;
    const char *open = parser->lexer.current;
    while (isspace((unsigned char)*open)) open++;
    const char *close = *open == '(' ? js_end(open + 1, ')') : NULL;
    const char *body = close != NULL ? close + 1 : NULL;
    while (body != NULL && isspace((unsigned char)*body)) body++;
    const char *end = body != NULL && *body == '{' ? js_end(body + 1, '}') : NULL;
    if (end == NULL) {
        html_error(parser, line, "the function '%.*s' is not finished: js fn name(a, b) { JavaScript }", name);
        return;
    }

    Html record = html_start(parser);
    char at[32];
    snprintf(at, sizeof(at), "%d\x1f", line);
    html_write(parser, &record, at, (int)strlen(at));
    html_write(parser, &record, name.start, name.length);
    html_write(parser, &record, "\x1f" "function ", 10);
    html_write(parser, &record, open, (int)(end + 1 - open));
    html_write(parser, &record, "\x1e", 1);
    for (int i = 0; i < record.text_length; i++) {
        parser->js = grow(parser, parser->js, parser->js_length, &parser->js_capacity, 1);
        parser->js[parser->js_length++] = record.text[i];
    }
    html_go(parser, end + 1);
    advance(parser);
}

/* At the end of the file, when every js fn is known. */
static void finish_js(Parser *parser, Program *program, int *import_capacity) {
    if (parser->js_user_count == 0) return;
    for (int i = 0; i < parser->js_user_count; i++) {
        parser->js_users[i]->token.start = parser->js != NULL ? parser->js : "";
        parser->js_users[i]->token.length = parser->js_length;
    }
    program->imports = grow(parser, program->imports, program->import_count, import_capacity, sizeof(Import));
    Import *import = &program->imports[program->import_count++];
    memset(import, 0, sizeof(*import));
    import->path = html_token(parser, "jabu/webjs");
    import->name = html_token(parser, "__webjs");
}

/* The pieces of one Html at the end of another. */
static void html_append(Parser *parser, Html *html, Html *more) {
    html_part(parser, more, NULL, NULL);
    for (int i = 0; i < more->count; i++) {
        Expr *expr = more->parts[i].expr;
        if (expr != NULL && expr->kind == EXPR_STRING && expr->is_piece) {
            for (int b = 0; b < expr->token.length; b++) html_byte(parser, html, expr->token.start[b]);
        } else {
            html_part(parser, html, expr, more->parts[i].stmt);
        }
    }
}

/* <p>...</p>, <Card />, <>...</>, <!doctype html> or a comment, with the lexer at the '<'. */
static void html_element(Parser *parser, Html *html) {
    int line = parser->lexer.line;
    if (html_at(parser, "<!--")) {
        const char *end = strstr(parser->lexer.current, "-->");
        if (end == NULL) {
            html_error(parser, line, "this HTML comment is missing its -->%.*s", html_token(parser, ""));
            return;
        }
        while (parser->lexer.current < end + 3) html_next(parser);
        return;
    }
    html->has_content = 1;
    if (html_at(parser, "<!")) {
        while (*parser->lexer.current != '\0' && *parser->lexer.current != '>') html_char(parser, html, html_next(parser));
        html_char(parser, html, '>');
        html_next(parser);
        return;
    }

    html_next(parser);
    Token tag = html_name(parser);
    if (tag.length == 0) {
        if (*parser->lexer.current != '>') {
            html_error(parser, line, "expected the name of a tag after '<' (for the character, write &lt;)%.*s", tag);
            return;
        }
        html_next(parser);
        html_nodes(parser, html);
        html_close(parser, tag);
        return;
    }
    if (isupper((unsigned char)tag.start[0]) || memchr(tag.start, '.', (size_t)tag.length) != NULL) {
        html_component(parser, html, tag);
        return;
    }

    Html own = html_start(parser);
    html_char(parser, &own, '<');
    html_write(parser, &own, tag.start, tag.length);
    int end;
    while ((end = html_tag_end(parser, tag)) == 0) {
        Token name = html_name(parser);
        if (token_text(tag, "script") && token_text(name, "server")) {
            html_error(parser, name.line, "<script server> must be the first thing inside an element like <div>%.*s", html_token(parser, ""));
            return;
        }
        html_attribute(parser, &own, name);
    }
    html_char(parser, &own, '>');

    if (end == 1 && !html_is_void(tag) && html_server_next(parser)) {
        /* the whole element goes to webjs.island, which gives it back with the values */
        HtmlHoist saved = html_hoist(parser);
        Expr *call = html_server(parser, &own);
        if (call != NULL) {
            html_nodes(parser, &own);
            html_close(parser, tag);
            html_write(parser, &own, "</", 2);
            html_write(parser, &own, tag.start, tag.length);
            html_char(parser, &own, '>');
            call->args[0] = html_finish(parser, &own, tag.line);
        }
        html_hoist_end(parser, saved, html);
        if (call != NULL) html_part(parser, html, html_value(parser, call, HTML_CONTENT, tag), NULL);
        return;
    }
    html_append(parser, html, &own);
    if (html_is_void(tag)) return;

    if (end == 1) {
        if (token_text(tag, "script") || token_text(tag, "style")) {
            /* JavaScript and CSS are full of { and <: they are copied as they are */
            char close[16];
            snprintf(close, sizeof(close), "</%.*s", tag.length, tag.start);
            while (*parser->lexer.current != '\0' && !html_at(parser, close)) html_char(parser, html, html_next(parser));
        } else {
            int keep = token_text(tag, "pre") || token_text(tag, "textarea");
            parser->keep_space += keep;
            html_nodes(parser, html);
            parser->keep_space -= keep;
        }
        html_close(parser, tag);
    }
    html_write(parser, html, "</", 2);
    html_write(parser, html, tag.start, tag.length);
    html_char(parser, html, '>');
}

/* Text, elements and {values}, until a closing tag, {else}, {/if}, {/for} or the end of the file. */
static void html_nodes(Parser *parser, Html *html) {
    for (;;) {
        char c = *parser->lexer.current;
        if (c == '\0' || html_at(parser, "</")) return;
        if (c == '<') {
            html_element(parser, html);
        } else if (c == '{') {
            if (html_at(parser, "{js:")) {
                html->has_content = 1;
                html_js_value(parser, html);
                continue;
            }
            Token word = html_keyword(parser);
            int line = parser->lexer.line;
            if (word.length > 0 && !token_text(word, "if") && !token_text(word, "for")) return;
            html->has_content = 1;
            if (word.length > 0) {
                parser->lexer.current = word.start + word.length;
                Stmt *stmt = word.length == 2 ? html_if(parser, html, html->list, line) : html_for(parser, html, html->list, line);
                html_part(parser, html, NULL, stmt);
            } else {
                html_next(parser);
                Token none = html_token(parser, "");
                Expr *value = html_code(parser, html);
                html_part(parser, html, html_value(parser, value, HTML_CONTENT, none), NULL);
            }
        } else if (isspace((unsigned char)c) && !parser->keep_space) {
            /* the indentation of the code doesn't go to the page */
            const char *start = parser->lexer.current;
            int line = parser->lexer.line;
            html_space(parser);
            if (parser->lexer.line > line) html_char(parser, html, '\n');
            else html_write(parser, html, start, (int)(parser->lexer.current - start));
        } else {
            if (!isspace((unsigned char)c)) html->has_content = 1;
            html_char(parser, html, html_next(parser));
        }
    }
}

static Expr *parse_html(Parser *parser) {
    int line = parser->current.line;
    parser->lexer.current = parser->current.start;
    parser->lexer.line = line;
    if (!parser->web) {
        html_error(parser, line, "HTML in the code needs 'import jabu/web' at the top of the file%.*s", html_token(parser, ""));
    }
    int keep_space = parser->keep_space;
    parser->keep_space = 0;
    Html html = html_start(parser);
    if (!parser->gave_up) html_element(parser, &html);
    parser->keep_space = keep_space;
    Expr *value = html_finish(parser, &html, line);

    /* back to code: the last '>' is the previous token */
    Token end = { TOKEN_GREATER, parser->lexer.current, 0, parser->lexer.line };
    parser->current = end;
    advance(parser);
    return value;
}

static Expr *parse_primary(Parser *parser) {
    if (match(parser, TOKEN_INT)) return new_expr(parser, EXPR_INT, parser->previous);
    if (match(parser, TOKEN_STRING)) return parse_string(parser);
    if (match(parser, TOKEN_TRUE) || match(parser, TOKEN_FALSE)) return new_expr(parser, EXPR_BOOL, parser->previous);
    if (match(parser, TOKEN_NONE)) return new_expr(parser, EXPR_NONE, parser->previous);
    if (match(parser, TOKEN_IDENT)) {
        if (starts_struct_literal(parser)) return parse_struct_literal(parser);
        return new_expr(parser, EXPR_NAME, parser->previous);
    }
    if (match(parser, TOKEN_FN)) return parse_anon_fn(parser);

    if (match(parser, TOKEN_LPAREN)) {
        Expr *inner = parse_expr(parser);
        expect(parser, TOKEN_RPAREN, "expected ')'");
        return inner;
    }

    if (match(parser, TOKEN_LBRACE)) {
        /* {"Ana": 20, "Bia": 25} */
        Expr *map = new_expr(parser, EXPR_MAP, parser->previous);
        int capacity = 0;
        int key_capacity = 0;
        while (!check(parser, TOKEN_RBRACE) && !check(parser, TOKEN_EOF)) {
            Expr *key = parse_expr(parser);
            expect(parser, TOKEN_COLON, "expected ':' between the key and the value");
            Expr *value = parse_expr(parser);
            map->keys = grow(parser, map->keys, map->arg_count, &key_capacity, sizeof(Expr *));
            map->keys[map->arg_count] = key;
            map->args = grow(parser, map->args, map->arg_count, &capacity, sizeof(Expr *));
            map->args[map->arg_count++] = value;
            if (!match(parser, TOKEN_COMMA)) break;
            if (parser->panic) break;
        }
        expect(parser, TOKEN_RBRACE, "expected '}' after the map");
        return map;
    }

    if (match(parser, TOKEN_LBRACKET)) {
        Expr *list = new_expr(parser, EXPR_LIST, parser->previous);
        int capacity = 0;
        while (!check(parser, TOKEN_RBRACKET) && !check(parser, TOKEN_EOF)) {
            list->args = grow(parser, list->args, list->arg_count, &capacity, sizeof(Expr *));
            list->args[list->arg_count++] = parse_expr(parser);
            if (!match(parser, TOKEN_COMMA)) break;
            if (parser->panic) break;
        }
        expect(parser, TOKEN_RBRACKET, "expected ']' after the list items");
        return list;
    }

    if (starts_html(parser)) return parse_html(parser);

    error_at(parser, parser->current, "expected a value");
    advance(parser);
    return new_expr(parser, EXPR_INT, parser->previous);
}

static Expr *parse_call(Parser *parser) {
    Expr *expr = parse_primary(parser);

    for (;;) {
        if (match(parser, TOKEN_DOT)) {
            expect(parser, TOKEN_IDENT, "expected a name after '.'");
            if (expr->kind == EXPR_NAME && starts_struct_literal(parser)) {
                Token module = expr->token;
                expr = parse_struct_literal(parser);
                Token name = expr->token;
                expr->token.start = module.start;
                expr->token.length = (int)(name.start + name.length - module.start);
                continue;
            }
            Expr *field = new_expr(parser, EXPR_FIELD, parser->previous);
            field->left = expr;
            expr = field;
            continue;
        }
        if (match(parser, TOKEN_LBRACKET)) {
            Expr *index = new_expr(parser, EXPR_INDEX, parser->previous);
            index->left = expr;
            index->right = parse_expr(parser);
            expect(parser, TOKEN_RBRACKET, "expected ']' after the index");
            expr = index;
            continue;
        }
        if (match(parser, TOKEN_QUESTION)) {
            Expr *attempt = new_expr(parser, EXPR_TRY, parser->previous);
            attempt->left = expr;
            expr = attempt;
            continue;
        }
        if (!match(parser, TOKEN_LPAREN)) break;
        Expr *call = new_expr(parser, EXPR_CALL, parser->previous);
        call->left = expr;
        int capacity = 0;
        if (!check(parser, TOKEN_RPAREN)) {
            do {
                call->args = grow(parser, call->args, call->arg_count, &capacity, sizeof(Expr *));
                call->args[call->arg_count++] = parse_expr(parser);
            } while (match(parser, TOKEN_COMMA));
        }
        expect(parser, TOKEN_RPAREN, "expected ')' after arguments");
        expr = call;
    }

    return expr;
}

static Expr *parse_unary(Parser *parser) {
    if (match(parser, TOKEN_MINUS) || match(parser, TOKEN_BANG)) {
        Expr *expr = new_expr(parser, EXPR_UNARY, parser->previous);
        expr->right = parse_unary(parser);
        return expr;
    }
    return parse_call(parser);
}

static Expr *binary(Parser *parser, Expr *left, Expr *(*next)(Parser *)) {
    Expr *expr = new_expr(parser, EXPR_BINARY, parser->previous);
    expr->left = left;
    expr->right = next(parser);
    return expr;
}

/* The right side of and, or, ?? and catch only runs sometimes, so nothing of it can go before the statement. */
static Expr *binary_lazy(Parser *parser, Expr *left, Expr *(*next)(Parser *)) {
    int can_hoist = parser->can_hoist;
    parser->can_hoist = 0;
    Expr *expr = binary(parser, left, next);
    parser->can_hoist = can_hoist;
    return expr;
}

static Expr *parse_factor(Parser *parser) {
    Expr *expr = parse_unary(parser);
    while (match(parser, TOKEN_STAR) || match(parser, TOKEN_SLASH) || match(parser, TOKEN_PERCENT)) {
        expr = binary(parser, expr, parse_unary);
    }
    return expr;
}

static Expr *parse_term(Parser *parser) {
    Expr *expr = parse_factor(parser);
    while (match(parser, TOKEN_PLUS) || match(parser, TOKEN_MINUS)) {
        expr = binary(parser, expr, parse_factor);
    }
    return expr;
}

static Expr *parse_comparison(Parser *parser) {
    Expr *expr = parse_term(parser);
    while (match(parser, TOKEN_LESS) || match(parser, TOKEN_LESS_EQUAL) ||
           match(parser, TOKEN_GREATER) || match(parser, TOKEN_GREATER_EQUAL)) {
        expr = binary(parser, expr, parse_term);
    }
    return expr;
}

static Expr *parse_equality(Parser *parser) {
    Expr *expr = parse_comparison(parser);
    while (match(parser, TOKEN_EQUAL_EQUAL) || match(parser, TOKEN_BANG_EQUAL)) {
        expr = binary(parser, expr, parse_comparison);
    }
    return expr;
}

static Block parse_block(Parser *parser);

static Expr *parse_and(Parser *parser) {
    Expr *expr = parse_equality(parser);
    while (match(parser, TOKEN_AND)) {
        expr = binary_lazy(parser, expr, parse_equality);
    }
    return expr;
}

static Expr *parse_or(Parser *parser) {
    Expr *expr = parse_and(parser);
    while (match(parser, TOKEN_OR)) {
        expr = binary_lazy(parser, expr, parse_and);
    }
    return expr;
}

/* value ?? fallback */
static Expr *parse_default(Parser *parser) {
    Expr *expr = parse_or(parser);
    while (match(parser, TOKEN_QUESTION_QUESTION)) {
        expr = binary_lazy(parser, expr, parse_or);
    }
    return expr;
}

/* value catch fallback, value catch e { ... }, value catch { ... } */
static Expr *parse_expr(Parser *parser) {
    Expr *expr = parse_default(parser);
    if (!match(parser, TOKEN_CATCH)) return expr;

    Expr *caught = new_expr(parser, EXPR_CATCH, parser->previous);
    caught->left = expr;
    int named_block = 0;
    if (check(parser, TOKEN_IDENT)) {
        Lexer peek = parser->lexer;
        named_block = lexer_next(&peek).kind == TOKEN_LBRACE;
    }
    if (named_block) {
        advance(parser);
        caught->name = parser->previous;
        caught->has_name = 1;
    }
    if (named_block || check(parser, TOKEN_LBRACE)) {
        caught->block = arena_alloc(parser->arena, sizeof(Block));
        *caught->block = parse_block(parser);
    } else {
        int can_hoist = parser->can_hoist;
        parser->can_hoist = 0;
        caught->right = parse_default(parser);
        parser->can_hoist = can_hoist;
    }
    return caught;
}

static Stmt *parse_stmt(Parser *parser);

static Token parse_base_type(Parser *parser);

/* A type, then ? for optional (int?), then ! and the error type (int ! str). "! str" alone can fail and gives nothing. */
static Token parse_type(Parser *parser) {
    Token start = parser->current;
    if (match(parser, TOKEN_BANG)) {
        parse_base_type(parser);
    } else {
        parse_base_type(parser);
        match(parser, TOKEN_QUESTION);
        if (match(parser, TOKEN_BANG)) parse_base_type(parser);
    }
    Token end = parser->previous;
    Token type = { TOKEN_IDENT, start.start, (int)(end.start + end.length - start.start), start.line };
    return type;
}

static Token parse_base_type(Parser *parser) {
    if (match(parser, TOKEN_FN)) {
        /* fn(int, str): bool, or with names that only explain: fn(req: Request, id: int): bool */
        Token start = parser->previous;
        expect(parser, TOKEN_LPAREN, "expected '(' after 'fn' in a type");
        if (!check(parser, TOKEN_RPAREN)) {
            do {
                Token first = parser->current;
                parse_type(parser);
                if (match(parser, TOKEN_COLON)) {
                    /* what came before ':' was the parameter's name */
                    if (first.kind != TOKEN_IDENT || parser->previous.start != first.start + first.length) {
                        error_at(parser, first, "before ':' goes the parameter's name, like fn(req: http.Request)");
                    }
                    parse_type(parser);
                }
            } while (match(parser, TOKEN_COMMA));
        }
        expect(parser, TOKEN_RPAREN, "expected ')' after the parameter types");
        if (match(parser, TOKEN_COLON)) parse_type(parser);
        Token end = parser->previous;
        Token type = { TOKEN_IDENT, start.start, (int)(end.start + end.length - start.start), start.line };
        return type;
    }
    if (match(parser, TOKEN_LBRACE)) {
        /* {str: int} */
        Token open = parser->previous;
        parse_type(parser);
        expect(parser, TOKEN_COLON, "expected ':' in the map type, like {str: int}");
        parse_type(parser);
        expect(parser, TOKEN_RBRACE, "expected '}' after the map type");
        Token close = parser->previous;
        Token type = { TOKEN_IDENT, open.start, (int)(close.start + close.length - open.start), open.line };
        return type;
    }
    if (match(parser, TOKEN_LBRACKET)) {
        Token open = parser->previous;
        parse_type(parser);
        expect(parser, TOKEN_RBRACKET, "expected ']' after the list type");
        Token close = parser->previous;
        Token type = { TOKEN_IDENT, open.start, (int)(close.start + close.length - open.start), open.line };
        return type;
    }
    expect(parser, TOKEN_IDENT, "expected a type");
    Token type = parser->previous;
    if (match(parser, TOKEN_DOT)) {
        expect(parser, TOKEN_IDENT, "expected a type name after '.'");
        type.length = (int)(parser->previous.start + parser->previous.length - type.start);
    }
    return type;
}

static Block parse_block(Parser *parser) {
    Block block = { NULL, 0 };
    int capacity = 0;
    Block outer = parser->before;
    int outer_capacity = parser->before_capacity;
    int can_hoist = parser->can_hoist;

    expect(parser, TOKEN_LBRACE, "expected '{'");
    while (!check(parser, TOKEN_RBRACE) && !check(parser, TOKEN_EOF)) {
        Token before = parser->current;
        parser->before.items = NULL;
        parser->before.count = 0;
        parser->before_capacity = 0;
        parser->can_hoist = 1;
        Stmt *stmt = parse_stmt(parser);
        for (int i = 0; i < parser->before.count; i++) {
            block.items = grow(parser, block.items, block.count, &capacity, sizeof(Stmt *));
            block.items[block.count++] = parser->before.items[i];
        }
        block.items = grow(parser, block.items, block.count, &capacity, sizeof(Stmt *));
        block.items[block.count++] = stmt;

        if (parser->panic) {
            if (parser->current.start == before.start) advance(parser);
            parser->panic = 0;
        }
    }
    parser->before = outer;
    parser->before_capacity = outer_capacity;
    parser->can_hoist = can_hoist;
    expect(parser, TOKEN_RBRACE, "expected '}'");
    return block;
}

static Stmt *parse_let(Parser *parser, int is_var) {
    Stmt *stmt = new_stmt(parser, STMT_LET);
    stmt->is_var = is_var;
    expect(parser, TOKEN_IDENT, "expected a name after 'let' or 'var'");
    stmt->name = parser->previous;
    if (match(parser, TOKEN_COLON)) {
        stmt->type = parse_type(parser);
        stmt->has_type = 1;
    }
    expect(parser, TOKEN_EQUAL, "expected '=' after the name");
    stmt->value = parse_expr(parser);
    return stmt;
}

static Stmt *parse_if(Parser *parser) {
    Stmt *stmt = new_stmt(parser, STMT_IF);
    if (match(parser, TOKEN_LET)) {
        /* if let name = optional { ... } */
        expect(parser, TOKEN_IDENT, "expected a name after 'if let'");
        stmt->name = parser->previous;
        stmt->is_let = 1;
        expect(parser, TOKEN_EQUAL, "expected '=' after the name");
    }
    stmt->value = parse_expr(parser);
    stmt->body = parse_block(parser);

    if (match(parser, TOKEN_ELSE)) {
        stmt->has_else = 1;
        if (match(parser, TOKEN_IF)) {
            parser->can_hoist = 0;   /* this condition only runs when the first is false */
            Stmt *nested = parse_if(parser);
            stmt->else_body.items = arena_alloc(parser->arena, sizeof(Stmt *));
            stmt->else_body.items[0] = nested;
            stmt->else_body.count = 1;
        } else {
            stmt->else_body = parse_block(parser);
        }
    }
    return stmt;
}

static Stmt *parse_for(Parser *parser) {
    Stmt *stmt = new_stmt(parser, STMT_FOR);
    expect(parser, TOKEN_IDENT, "expected a name after 'for'");
    stmt->name = parser->previous;
    if (match(parser, TOKEN_COMMA)) {
        expect(parser, TOKEN_IDENT, "expected a second name after ','");
        stmt->second = parser->previous;
        stmt->has_second = 1;
    }
    expect(parser, TOKEN_IN, "expected 'in'");
    stmt->from = parse_expr(parser);
    if (match(parser, TOKEN_TO)) {
        stmt->to = parse_expr(parser);
    }
    stmt->body = parse_block(parser);
    return stmt;
}

static Stmt *parse_while(Parser *parser) {
    Stmt *stmt = new_stmt(parser, STMT_WHILE);
    parser->can_hoist = 0;   /* the condition runs again each time */
    stmt->value = parse_expr(parser);
    stmt->body = parse_block(parser);
    return stmt;
}

static Stmt *parse_stmt(Parser *parser) {
    if (match(parser, TOKEN_LET)) return parse_let(parser, 0);
    if (match(parser, TOKEN_VAR)) return parse_let(parser, 1);
    if (match(parser, TOKEN_IF)) return parse_if(parser);
    if (match(parser, TOKEN_FOR)) return parse_for(parser);
    if (match(parser, TOKEN_WHILE)) return parse_while(parser);
    if (match(parser, TOKEN_BREAK)) return new_stmt(parser, STMT_BREAK);
    if (match(parser, TOKEN_CONTINUE)) return new_stmt(parser, STMT_CONTINUE);

    if (match(parser, TOKEN_RETURN)) {
        Stmt *stmt = new_stmt(parser, STMT_RETURN);
        if (!check(parser, TOKEN_RBRACE)) {
            stmt->value = parse_expr(parser);
        }
        return stmt;
    }

    Expr *expr = parse_expr(parser);

    if (match(parser, TOKEN_EQUAL)) {
        Stmt *stmt = new_stmt(parser, STMT_ASSIGN);
        if (expr->kind == EXPR_FIELD || expr->kind == EXPR_INDEX) {
            stmt->target = expr;
        } else if (expr->kind != EXPR_NAME) {
            error_at(parser, parser->previous, "can only assign to a name or a field");
        }
        stmt->name = expr->token;
        stmt->value = parse_expr(parser);
        return stmt;
    }

    Stmt *stmt = new_stmt(parser, STMT_EXPR);
    stmt->value = expr;
    return stmt;
}

static void parse_struct(Parser *parser, StructDecl *decl) {
    expect(parser, TOKEN_IDENT, "expected a struct name after 'struct'");
    decl->name = parser->previous;
    decl->path = parser->path;
    expect(parser, TOKEN_LBRACE, "expected '{' after the struct name");

    int capacity = 0;
    while (!check(parser, TOKEN_RBRACE) && !check(parser, TOKEN_EOF)) {
        decl->fields = grow(parser, decl->fields, decl->field_count, &capacity, sizeof(Param));
        Param *field = &decl->fields[decl->field_count++];
        expect(parser, TOKEN_IDENT, "expected a field name");
        field->name = parser->previous;
        expect(parser, TOKEN_COLON, "expected ':' and a type after the field name");
        field->type = parse_type(parser);
        field->value = match(parser, TOKEN_EQUAL) ? parse_expr(parser) : NULL;
        match(parser, TOKEN_COMMA);
        if (parser->panic) break;
    }
    expect(parser, TOKEN_RBRACE, "expected '}' after the fields");
}

static void parse_import(Parser *parser, Import *import) {
    if (match(parser, TOKEN_STRING)) {
        import->path = parser->previous;
        import->path.start++;
        import->path.length -= 2;
    } else {
        expect(parser, TOKEN_IDENT, "expected a module name or a path in quotes after 'import'");
        import->path = parser->previous;
        /* import std/http: a path without quotes, written together */
        while (check(parser, TOKEN_SLASH) && parser->current.start == import->path.start + import->path.length) {
            advance(parser);
            Token slash = parser->previous;
            if (!check(parser, TOKEN_IDENT) || parser->current.start != slash.start + 1) {
                error_at(parser, parser->current, "expected a name after '/' in the import");
                break;
            }
            advance(parser);
            import->path.length = (int)(parser->previous.start + parser->previous.length - import->path.start);
        }
    }

    if (token_text(import->path, "jabu/web") || token_text(import->path, "std/web")) parser->web = 1;

    /* import "./eventos/": a folder, named by its last part */
    import->is_folder = 0;
    Token whole = import->path;
    if (whole.length > 1 && (whole.start[whole.length - 1] == '/' || whole.start[whole.length - 1] == '\\')) {
        import->is_folder = 1;
        whole.length--;
    }

    /* The module name is the last part of the path, without '.jabu'. */
    Token name = whole;
    for (int i = 0; i < whole.length; i++) {
        char c = whole.start[i];
        if (c == '/' || c == '\\') {
            name.start = whole.start + i + 1;
            name.length = whole.length - i - 1;
        }
    }
    if (name.length > 5 && memcmp(name.start + name.length - 5, ".jabu", 5) == 0) name.length -= 5;
    int renamed = 0;
    if (match(parser, TOKEN_AS)) {
        expect(parser, TOKEN_IDENT, "expected a name after 'as'");
        name = parser->previous;
        renamed = 1;
    }
    import->name = name;
    import->picks = NULL;
    import->aliases = NULL;
    import->pick_count = 0;
    import->is_selective = 0;

    /* import jabcord: Client, send as enviar */
    if (import->is_folder && check(parser, TOKEN_COLON)) {
        error_at(parser, parser->current, "a folder import can't pick names: use folder.name() to call a function of every file");
    }
    if (match(parser, TOKEN_COLON)) {
        if (renamed) {
            error_at(parser, parser->previous, "use 'as' on each name instead: import module: name as other");
        }
        import->is_selective = 1;
        int pick_capacity = 0;
        int alias_capacity = 0;
        do {
            expect(parser, TOKEN_IDENT, "expected a name to import after ':' (import module: name, other)");
            Token pick = parser->previous;
            Token alias = pick;
            if (match(parser, TOKEN_AS)) {
                expect(parser, TOKEN_IDENT, "expected a name after 'as'");
                alias = parser->previous;
            }
            import->picks = grow(parser, import->picks, import->pick_count, &pick_capacity, sizeof(Token));
            import->aliases = grow(parser, import->aliases, import->pick_count, &alias_capacity, sizeof(Token));
            import->picks[import->pick_count] = pick;
            import->aliases[import->pick_count] = alias;
            import->pick_count++;
        } while (match(parser, TOKEN_COMMA));
    }

    int valid = name.length > 0 && (isalpha((unsigned char)name.start[0]) || name.start[0] == '_');
    for (int i = 0; i < name.length && valid; i++) {
        valid = isalnum((unsigned char)name.start[i]) || name.start[i] == '_';
    }
    if (!valid) {
        Token at = parser->previous;
        error_at(parser, at, "a module file name can only have letters, numbers and '_'");
    }
}

static Block parse_block(Parser *parser);
static Token parse_type(Parser *parser);
static void parse_fn_rest(Parser *parser, FnDecl *fn);

static void parse_fn(Parser *parser, FnDecl *fn) {
    expect(parser, TOKEN_IDENT, "expected a function name after 'fn'");
    fn->name = parser->previous;
    fn->path = parser->path;
    expect(parser, TOKEN_LPAREN, "expected '(' after the function name");
    parse_fn_rest(parser, fn);
}

/* fn(req: Request) { ... } in the middle of the code. It becomes a normal function with a hidden
   name, and the expression is just that name, like passing a named function. It sees only its
   parameters, the functions and the modules, not the variables around it. */
static Expr *parse_anon_fn(Parser *parser) {
    Token at = parser->previous;
    FnDecl fn;
    memset(&fn, 0, sizeof(fn));
    fn.path = parser->path;
    fn.is_anon = 1;

    char *name = arena_alloc(parser->arena, 32);
    snprintf(name, 32, "__fn%d_%d", parser->anon_count + 1, at.line);
    fn.name = at;
    fn.name.kind = TOKEN_IDENT;
    fn.name.start = name;
    fn.name.length = (int)strlen(name);

    expect(parser, TOKEN_LPAREN, "expected '(' after 'fn'");
    parse_fn_rest(parser, &fn);

    parser->anon = grow(parser, parser->anon, parser->anon_count, &parser->anon_capacity, sizeof(FnDecl));
    parser->anon[parser->anon_count++] = fn;
    return new_expr(parser, EXPR_NAME, fn.name);
}

static void parse_fn_rest(Parser *parser, FnDecl *fn) {
    int capacity = 0;
    if (!check(parser, TOKEN_RPAREN)) {
        do {
            fn->params = grow(parser, fn->params, fn->param_count, &capacity, sizeof(Param));
            Param *param = &fn->params[fn->param_count++];
            expect(parser, TOKEN_IDENT, "expected a parameter name");
            param->name = parser->previous;
            if (fn->is_anon && !check(parser, TOKEN_COLON)) {
                /* fn(req, res) { }: the types come from where the function goes */
                param->type = param->name;
                param->type.length = 0;
                continue;
            }
            expect(parser, TOKEN_COLON, "expected ':' and a type after the parameter name");
            param->type = parse_type(parser);
        } while (match(parser, TOKEN_COMMA));
    }
    expect(parser, TOKEN_RPAREN, "expected ')' after the parameters");

    if (match(parser, TOKEN_COLON)) {
        fn->return_type = parse_type(parser);
        fn->has_return_type = 1;
    }

    if (fn->is_extern) {
        fn->body.items = NULL;
        fn->body.count = 0;
        return;
    }
    fn->body = parse_block(parser);
}

static int html_js_fn_next(Parser *parser) {
    Lexer peek = parser->lexer;
    return lexer_next(&peek).kind == TOKEN_FN;
}

int parse_program(const char *source, const char *path, Arena *arena, Program *program) {
    Parser parser;
    memset(&parser, 0, sizeof(parser));
    parser.arena = arena;
    parser.path = path;
    lexer_init(&parser.lexer, source);
    advance(&parser);

    program->fns = NULL;
    program->fn_count = 0;
    program->structs = NULL;
    program->struct_count = 0;
    program->imports = NULL;
    program->import_count = 0;
    int capacity = 0;
    int struct_capacity = 0;
    int import_capacity = 0;

    while (!check(&parser, TOKEN_EOF)) {
        int is_pub = match(&parser, TOKEN_PUB);
        int is_extern = match(&parser, TOKEN_EXTERN);
        if ((is_pub || is_extern) && !check(&parser, TOKEN_FN) && !check(&parser, TOKEN_STRUCT)) {
            error_at(&parser, parser.current, "expected 'fn' or 'struct' after 'pub'");
        }
        if (is_extern && !check(&parser, TOKEN_FN)) {
            error_at(&parser, parser.current, "expected 'fn' after 'extern'");
        }
        if (!is_pub && !is_extern && check(&parser, TOKEN_IDENT) && token_text(parser.current, "js") && html_js_fn_next(&parser)) {
            advance(&parser);
            advance(&parser);
            parse_js_fn(&parser);
        } else if (match(&parser, TOKEN_FN)) {
            program->fns = grow(&parser, program->fns, program->fn_count, &capacity, sizeof(FnDecl));
            program->fns[program->fn_count].is_pub = is_pub;
            program->fns[program->fn_count].is_extern = is_extern;
            parse_fn(&parser, &program->fns[program->fn_count++]);
        } else if (match(&parser, TOKEN_IMPORT)) {
            program->imports = grow(&parser, program->imports, program->import_count, &import_capacity, sizeof(Import));
            parse_import(&parser, &program->imports[program->import_count++]);
        } else if (match(&parser, TOKEN_STRUCT)) {
            program->structs = grow(&parser, program->structs, program->struct_count, &struct_capacity, sizeof(StructDecl));
            program->structs[program->struct_count].is_pub = is_pub;
            parse_struct(&parser, &program->structs[program->struct_count++]);
        } else {
            if (check(&parser, TOKEN_IDENT) || check(&parser, TOKEN_LET) || check(&parser, TOKEN_VAR) ||
                check(&parser, TOKEN_IF) || check(&parser, TOKEN_FOR) || check(&parser, TOKEN_WHILE)) {
                /* Code outside a function: the most common first mistake. */
                error_at(&parser, parser.current, "this code is outside a function. Put it inside 'fn main() { ... }'");
            } else {
                error_at(&parser, parser.current, "expected 'fn', 'struct' or 'import'");
            }
            while (!check(&parser, TOKEN_FN) && !check(&parser, TOKEN_STRUCT) && !check(&parser, TOKEN_IMPORT) &&
                   !check(&parser, TOKEN_PUB) && !check(&parser, TOKEN_EOF)) {
                advance(&parser);
            }
        }
        parser.panic = 0;
    }

    finish_js(&parser, program, &import_capacity);

    /* the fn(...) { } written inside the code join the functions of the file */
    for (int i = 0; i < parser.anon_count; i++) {
        program->fns = grow(&parser, program->fns, program->fn_count, &capacity, sizeof(FnDecl));
        program->fns[program->fn_count++] = parser.anon[i];
    }

    return !parser.had_error;
}
