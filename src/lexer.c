#include "lexer.h"
#include <ctype.h>

void lexer_init(Lexer *lexer, const char *source) {
    lexer->current = source;
    lexer->line = 1;
}

static void skip_whitespace(Lexer *lexer) {
    for (;;) {
        char c = *lexer->current;
        if (c == '\n') {
            lexer->line++;
            lexer->current++;
        } else if (c == ' ' || c == '\t' || c == '\r') {
            lexer->current++;
        } else {
            return;
        }
    }
}

static Token make_token(Lexer *lexer, TokenKind kind, int length) {
    Token token = { kind, lexer->current, length, lexer->line };
    lexer->current += length;
    return token;
}

Token lexer_next(Lexer *lexer) {
    skip_whitespace(lexer);

    char c = *lexer->current;

    if (isdigit((unsigned char)c)) {
        int length = 1;
        while (isdigit((unsigned char)lexer->current[length])) {
            length++;
        }
        return make_token(lexer, TOKEN_INT, length);
    }

    switch (c) {
        case '\0': return make_token(lexer, TOKEN_EOF, 0);
        case '(': return make_token(lexer, TOKEN_LPAREN, 1);
        case ')': return make_token(lexer, TOKEN_RPAREN, 1);
        case '{': return make_token(lexer, TOKEN_LBRACE, 1);
        case '}': return make_token(lexer, TOKEN_RBRACE, 1);
    }

    return make_token(lexer, TOKEN_ERROR, 1);
}