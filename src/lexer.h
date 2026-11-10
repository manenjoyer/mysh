/*
 * lexer.h - Lexical analyzer (tokenizer) for mysh.
 */
#ifndef LEXER_H
#define LEXER_H

#include "common.h"

typedef enum {
    TOKEN_WORD,        /* Argument, command name, filename */
    TOKEN_PIPE,        /* | */
    TOKEN_AND,         /* & */
    TOKEN_SEMICOLON,   /* ; */
    TOKEN_AND_IF,      /* && */
    TOKEN_OR_IF,       /* || */
    TOKEN_LPAREN,      /* ( */
    TOKEN_RPAREN,      /* ) */
    TOKEN_LESS,        /* < */
    TOKEN_GREATER,     /* > */
    TOKEN_D_GREATER,   /* >> */
    TOKEN_NEWLINE,     /* \n */
    TOKEN_EOF          /* End of input */
} TokenKind;

typedef struct Token {
    TokenKind kind;
    char *value;
    size_t line;
    bool plain;        /* True if unquoted and unescaped word */
} Token;

typedef struct TokenStream {
    Token *tokens;
    size_t count;
    size_t capacity;
    size_t cursor;
} TokenStream;

TokenStream *lexer_tokenize(const char *input, char **error_msg);
void token_stream_free(TokenStream *stream);
const char *token_kind_to_string(TokenKind kind);
void lexer_dump_tokens(const TokenStream *stream);

/* Helper functions for parser */
Token *token_stream_peek(TokenStream *stream);
Token *token_stream_peek_offset(TokenStream *stream, size_t offset);
Token *token_stream_next(TokenStream *stream);
bool token_stream_match(TokenStream *stream, TokenKind kind);
bool token_stream_consume(TokenStream *stream, TokenKind kind, Token *out);

#endif /* LEXER_H */
