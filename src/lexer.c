#include "lexer.h"

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} DynString;

static void dynstring_init(DynString *ds) {
    ds->cap = 32;
    ds->len = 0;
    ds->data = safe_malloc(ds->cap);
    ds->data[0] = '\0';
}

static void dynstring_append_char(DynString *ds, char c) {
    if (ds->len + 2 > ds->cap) {
        ds->cap *= 2;
        ds->data = safe_realloc(ds->data, ds->cap);
    }
    ds->data[ds->len++] = c;
    ds->data[ds->len] = '\0';
}

static char *dynstring_finish(DynString *ds) {
    char *res = ds->data;
    ds->data = NULL;
    ds->len = 0;
    ds->cap = 0;
    return res;
}

static void dynstring_free(DynString *ds) {
    if (ds->data) {
        free(ds->data);
        ds->data = NULL;
    }
}

static bool is_metachar(char c) {
    return c == ' ' || c == '\t' || c == '\n' ||
           c == '|' || c == '&' || c == ';' ||
           c == '(' || c == ')' || c == '<' || c == '>';
}

static void token_stream_add(TokenStream *stream, TokenKind kind, char *value, size_t line) {
    if (stream->count + 1 >= stream->capacity) {
        stream->capacity = (stream->capacity == 0) ? 16 : stream->capacity * 2;
        stream->tokens = safe_realloc(stream->tokens, stream->capacity * sizeof(Token));
    }
    stream->tokens[stream->count].kind = kind;
    stream->tokens[stream->count].value = value;
    stream->tokens[stream->count].line = line;
    stream->count++;
}

TokenStream *lexer_tokenize(const char *input, char **error_msg) {
    TokenStream *stream = safe_malloc(sizeof(TokenStream));
    stream->tokens = NULL;
    stream->count = 0;
    stream->capacity = 0;
    stream->cursor = 0;

    if (!input) {
        token_stream_add(stream, TOKEN_EOF, NULL, 1);
        return stream;
    }

    size_t i = 0;
    size_t line = 1;

    while (input[i] != '\0') {
        char c = input[i];

        // Line continuation outside quotes: backslash followed by newline
        if (c == '\\' && input[i + 1] == '\n') {
            i += 2;
            line++;
            continue;
        }

        // Whitespace (spaces and tabs)
        if (c == ' ' || c == '\t') {
            i++;
            continue;
        }

        // Comments: '#' at the start of a word
        if (c == '#') {
            // Skip until newline or EOF
            while (input[i] != '\0' && input[i] != '\n') {
                i++;
            }
            continue;
        }

        // Newline operator
        if (c == '\n') {
            token_stream_add(stream, TOKEN_NEWLINE, safe_strdup("\n"), line);
            i++;
            line++;
            continue;
        }

        // Operators with maximal munch
        if (c == '|') {
            if (input[i + 1] == '|') {
                token_stream_add(stream, TOKEN_OR_IF, safe_strdup("||"), line);
                i += 2;
            } else {
                token_stream_add(stream, TOKEN_PIPE, safe_strdup("|"), line);
                i++;
            }
            continue;
        }

        if (c == '&') {
            if (input[i + 1] == '&') {
                token_stream_add(stream, TOKEN_AND_IF, safe_strdup("&&"), line);
                i += 2;
            } else {
                token_stream_add(stream, TOKEN_AND, safe_strdup("&"), line);
                i++;
            }
            continue;
        }

        if (c == ';') {
            token_stream_add(stream, TOKEN_SEMICOLON, safe_strdup(";"), line);
            i++;
            continue;
        }

        if (c == '(') {
            token_stream_add(stream, TOKEN_LPAREN, safe_strdup("("), line);
            i++;
            continue;
        }

        if (c == ')') {
            token_stream_add(stream, TOKEN_RPAREN, safe_strdup(")"), line);
            i++;
            continue;
        }

        if (c == '<') {
            token_stream_add(stream, TOKEN_LESS, safe_strdup("<"), line);
            i++;
            continue;
        }

        if (c == '>') {
            if (input[i + 1] == '>') {
                token_stream_add(stream, TOKEN_D_GREATER, safe_strdup(">>"), line);
                i += 2;
            } else {
                token_stream_add(stream, TOKEN_GREATER, safe_strdup(">"), line);
                i++;
            }
            continue;
        }

        // Otherwise, it must be a WORD
        DynString word;
        dynstring_init(&word);
        bool has_chars = false;
        size_t start_line = line;

        while (input[i] != '\0') {
            c = input[i];

            if (c == '\\') {
                char next = input[i + 1];
                if (next == '\n') {
                    // Line continuation within word
                    i += 2;
                    line++;
                    continue;
                } else if (next == '\0') {
                    if (error_msg) {
                        *error_msg = safe_strdup("syntax error: unexpected EOF after '\\'");
                    }
                    dynstring_free(&word);
                    token_stream_free(stream);
                    return NULL;
                } else {
                    dynstring_append_char(&word, next);
                    has_chars = true;
                    i += 2;
                }
            } else if (c == '\'') {
                // Single quotes: everything literal until closing quote
                i++;
                has_chars = true; // Even '' is a valid empty argument
                while (input[i] != '\'') {
                    if (input[i] == '\0') {
                        if (error_msg) {
                            *error_msg = safe_strdup("syntax error: unclosed single quote");
                        }
                        dynstring_free(&word);
                        token_stream_free(stream);
                        return NULL;
                    }
                    if (input[i] == '\n') line++;
                    dynstring_append_char(&word, input[i]);
                    i++;
                }
                i++; // Skip closing quote
            } else if (c == '"') {
                // Double quotes
                i++;
                has_chars = true; // Even "" is a valid empty argument
                while (input[i] != '"') {
                    if (input[i] == '\0') {
                        if (error_msg) {
                            *error_msg = safe_strdup("syntax error: unclosed double quote");
                        }
                        dynstring_free(&word);
                        token_stream_free(stream);
                        return NULL;
                    }
                    if (input[i] == '\\') {
                        char next = input[i + 1];
                        if (next == '"' || next == '\\' || next == '\n') {
                            if (next == '\n') {
                                i += 2;
                                line++;
                                continue;
                            } else {
                                dynstring_append_char(&word, next);
                                i += 2;
                            }
                        } else {
                            // In double quotes, backslash retains literal meaning before other characters
                            dynstring_append_char(&word, '\\');
                            i++;
                        }
                    } else {
                        if (input[i] == '\n') line++;
                        dynstring_append_char(&word, input[i]);
                        i++;
                    }
                }
                i++; // Skip closing quote
            } else if (is_metachar(c)) {
                // Reached an unquoted metacharacter: end of this word
                break;
            } else {
                dynstring_append_char(&word, c);
                has_chars = true;
                i++;
            }
        }

        if (has_chars) {
            token_stream_add(stream, TOKEN_WORD, dynstring_finish(&word), start_line);
        } else {
            dynstring_free(&word);
        }
    }

    token_stream_add(stream, TOKEN_EOF, safe_strdup(""), line);
    return stream;
}

void token_stream_free(TokenStream *stream) {
    if (!stream) return;
    for (size_t i = 0; i < stream->count; i++) {
        if (stream->tokens[i].value) {
            free(stream->tokens[i].value);
        }
    }
    free(stream->tokens);
    free(stream);
}

const char *token_kind_to_string(TokenKind kind) {
    switch (kind) {
        case TOKEN_WORD: return "TOKEN_WORD";
        case TOKEN_PIPE: return "TOKEN_PIPE";
        case TOKEN_AND: return "TOKEN_AND";
        case TOKEN_SEMICOLON: return "TOKEN_SEMICOLON";
        case TOKEN_AND_IF: return "TOKEN_AND_IF";
        case TOKEN_OR_IF: return "TOKEN_OR_IF";
        case TOKEN_LPAREN: return "TOKEN_LPAREN";
        case TOKEN_RPAREN: return "TOKEN_RPAREN";
        case TOKEN_LESS: return "TOKEN_LESS";
        case TOKEN_GREATER: return "TOKEN_GREATER";
        case TOKEN_D_GREATER: return "TOKEN_D_GREATER";
        case TOKEN_NEWLINE: return "TOKEN_NEWLINE";
        case TOKEN_EOF: return "TOKEN_EOF";
        default: return "TOKEN_UNKNOWN";
    }
}

void lexer_dump_tokens(const TokenStream *stream) {
    if (!stream) return;
    for (size_t i = 0; i < stream->count; i++) {
        const Token *tok = &stream->tokens[i];
        if (tok->kind == TOKEN_WORD) {
            printf("%s: '%s'\n", token_kind_to_string(tok->kind), tok->value ? tok->value : "");
        } else if (tok->kind == TOKEN_NEWLINE) {
            printf("%s: '\\n'\n", token_kind_to_string(tok->kind));
        } else if (tok->kind == TOKEN_EOF) {
            printf("%s\n", token_kind_to_string(tok->kind));
        } else {
            printf("%s: '%s'\n", token_kind_to_string(tok->kind), tok->value ? tok->value : "");
        }
    }
}

Token *token_stream_peek(TokenStream *stream) {
    if (!stream || stream->cursor >= stream->count) return NULL;
    return &stream->tokens[stream->cursor];
}

Token *token_stream_peek_offset(TokenStream *stream, size_t offset) {
    if (!stream || stream->cursor + offset >= stream->count) return NULL;
    return &stream->tokens[stream->cursor + offset];
}

Token *token_stream_next(TokenStream *stream) {
    if (!stream || stream->cursor >= stream->count) return NULL;
    return &stream->tokens[stream->cursor++];
}

bool token_stream_match(TokenStream *stream, TokenKind kind) {
    Token *tok = token_stream_peek(stream);
    return tok && tok->kind == kind;
}

bool token_stream_consume(TokenStream *stream, TokenKind kind, Token *out) {
    if (token_stream_match(stream, kind)) {
        Token *tok = token_stream_next(stream);
        if (out) *out = *tok;
        return true;
    }
    return false;
}
