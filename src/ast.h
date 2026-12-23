#ifndef JABU_AST_H
#define JABU_AST_H

#include "lexer.h"

typedef struct Expr Expr;
typedef struct Stmt Stmt;

typedef struct {
    Stmt **items;
    int count;
} Block;

typedef enum {
    EXPR_INT,
    EXPR_STRING,
    EXPR_BOOL,
    EXPR_NAME,
    EXPR_UNARY,
    EXPR_BINARY,
    EXPR_CALL,
    EXPR_FIELD,
    EXPR_INTERP,
    EXPR_STRUCT,
    EXPR_LIST,
    EXPR_INDEX,
    EXPR_MAP,
    EXPR_NONE,      /* none */
    EXPR_TRY,       /* value? : stop here and pass the error (or none) up */
    EXPR_CATCH,     /* value catch fallback, or value catch e { ... } */
    EXPR_HTML       /* a {value} inside HTML: left is the value, html says where it is */
} ExprKind;

typedef enum {
    HTML_CONTENT,   /* <p>{value}</p> */
    HTML_ATTRIBUTE, /* class={value}: writes the whole attribute, or nothing when it is false */
    HTML_URL,       /* href={value}: the same, and the address is checked */
    HTML_INSIDE,    /* class="card {value}" */
    HTML_JSON       /* <script server total={value}>: data for the JavaScript */
} HtmlPlace;

struct Expr {
    ExprKind kind;
    Token token;
    Expr *left;
    Expr *right;
    Expr **args;
    int arg_count;
    Token *names;  /* the fields of a struct, or the props of a component: <Card titulo="Oi"> */
    Expr **keys;   /* the keys of a map literal; the values are in args */
    int is_piece;
    Block *block;  /* the block of "catch e { ... }" */
    int has_name;  /* "catch e": the name is in name */
    Token name;
    HtmlPlace html;   /* for EXPR_HTML; the attribute is in name */
};



typedef enum {
    STMT_LET,
    STMT_ASSIGN,
    STMT_EXPR,
    STMT_RETURN,
    STMT_IF,
    STMT_FOR,
    STMT_WHILE,
    STMT_BREAK,
    STMT_CONTINUE
} StmtKind;

struct Stmt {
    StmtKind kind;
    int line;
    Token name;
    Token second;    /* for key, value in map / for i, item in list */
    int has_second;
    Expr *target;
    Token type;
    int has_type;
    int is_var;
    Expr *value;
    Expr *from;
    Expr *to;
    Block body;
    Block else_body;
    int has_else;
    int is_let;      /* if let name = optional { ... } */
};

typedef struct {
    Token name;
    Token type;
    Expr *value;   /* struct fields only: the default, as in "ativo: bool = true" (NULL when there is none) */
} Param;

typedef struct {
    Token name;
    Param *params;
    int param_count;
    Token return_type;
    int has_return_type;
    Block body;
    const char *path;
    int is_pub;
    int is_extern;  /* written in C by the runtime; only the standard library has these */
    int is_anon;    /* fn(x: int) { ... } written inside other code, under a hidden name */
} FnDecl;

typedef struct {
    Token name;
    Param *fields;
    int field_count;
    const char *path;
    int is_pub;
} StructDecl;

/* import math, or import "libs/math": the module is called by the last part of the path,
   or by the name after 'as'.
   import math: dobro, Ponto as P brings only those names, used without "math.". */
typedef struct {
    Token path;
    Token name;
    Token *picks;      /* the names in the module */
    Token *aliases;    /* the names in this file (the same, or the one after 'as') */
    int pick_count;
    int is_selective;
    int is_folder;   /* import "./eventos/": every .jabu file of the folder */
} Import;

typedef struct {
    FnDecl *fns;
    int fn_count;
    StructDecl *structs;
    int struct_count;
    Import *imports;
    int import_count;
} Program;

void ast_print(const Program *program);

#endif
