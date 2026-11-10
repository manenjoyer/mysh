#include "parser.h"

static void set_syntax_error(char **error_msg, const Token *tok) {
    if (!error_msg) return;
    char buf[128];
    if (!tok || tok->kind == TOKEN_EOF) {
        snprintf(buf, sizeof(buf), "syntax error: unexpected end of file");
    } else if (tok->kind == TOKEN_NEWLINE) {
        snprintf(buf, sizeof(buf), "syntax error near unexpected token 'newline'");
    } else if (tok->value) {
        snprintf(buf, sizeof(buf), "syntax error near unexpected token '%s'", tok->value);
    } else {
        snprintf(buf, sizeof(buf), "syntax error near unexpected token");
    }
    *error_msg = safe_strdup(buf);
}

static void skip_newlines(TokenStream *stream) {
    while (token_stream_match(stream, TOKEN_NEWLINE)) {
        token_stream_next(stream);
    }
}

static AstNode *parse_list(TokenStream *stream, char **error_msg);
static AstNode *parse_and_or(TokenStream *stream, char **error_msg);
static AstNode *parse_pipeline(TokenStream *stream, char **error_msg);
static AstNode *parse_command(TokenStream *stream, char **error_msg);
static AstNode *parse_subshell(TokenStream *stream, char **error_msg);
static AstNode *parse_simple(TokenStream *stream, char **error_msg);
static Redirection *parse_redirections(TokenStream *stream, char **error_msg);

static Redirection *parse_single_redirection(TokenStream *stream, char **error_msg) {
    Token *tok = token_stream_peek(stream);
    if (!tok) return NULL;

    RedirType type;
    if (tok->kind == TOKEN_LESS) {
        type = REDIR_INPUT;
    } else if (tok->kind == TOKEN_GREATER) {
        type = REDIR_OUTPUT;
    } else if (tok->kind == TOKEN_D_GREATER) {
        type = REDIR_APPEND;
    } else {
        return NULL;
    }

    token_stream_next(stream); // consume redir operator

    Token *target = token_stream_peek(stream);
    if (!target || target->kind != TOKEN_WORD) {
        set_syntax_error(error_msg, target);
        return NULL;
    }

    token_stream_next(stream); // consume word
    if (strncmp(target->value, "/dev/tcp/", 9) == 0 ||
        strncmp(target->value, "/dev/udp/", 9) == 0) {
        if (error_msg && !*error_msg) {
            *error_msg = safe_strdup("network redirections are not supported");
        }
        return NULL;
    }
    return redirection_create(type, target->value);
}

static Redirection *parse_redirections(TokenStream *stream, char **error_msg) {
    Redirection *head = NULL;
    Redirection *tail = NULL;

    while (token_stream_match(stream, TOKEN_LESS) ||
           token_stream_match(stream, TOKEN_GREATER) ||
           token_stream_match(stream, TOKEN_D_GREATER)) {
        Redirection *r = parse_single_redirection(stream, error_msg);
        if (!r) {
            redirection_free(head);
            return NULL;
        }
        if (!head) {
            head = r;
            tail = r;
        } else {
            tail->next = r;
            tail = r;
        }
    }
    return head;
}

static bool is_unsupported_keyword(const char *w) {
    static const char *const keywords[] = {
        "if", "then", "elif", "else", "fi",
        "while", "until", "for", "do", "done",
        "case", "esac", "function", "select",
        "[[", "]]", NULL
    };
    for (size_t i = 0; keywords[i]; i++) {
        if (strcmp(w, keywords[i]) == 0) return true;
    }
    return false;
}

static bool is_assignment_word(const char *w) {
    const char *eq = strchr(w, '=');
    if (!eq || eq == w) return false;
    if (!(isalpha((unsigned char)w[0]) || w[0] == '_')) return false;
    for (const char *p = w + 1; p < eq; p++) {
        if (!(isalnum((unsigned char)*p) || *p == '_')) return false;
    }
    return true;
}

static AstNode *parse_simple(TokenStream *stream, char **error_msg) {
    size_t argv_cap = 8;
    int argc = 0;
    char **argv = safe_malloc(argv_cap * sizeof(char *));
    Redirection *head_redir = NULL;
    Redirection *tail_redir = NULL;

    while (true) {
        if (token_stream_match(stream, TOKEN_LESS) ||
            token_stream_match(stream, TOKEN_GREATER) ||
            token_stream_match(stream, TOKEN_D_GREATER)) {
            Redirection *r = parse_single_redirection(stream, error_msg);
            if (!r) {
                for (int i = 0; i < argc; i++) free(argv[i]);
                free(argv);
                redirection_free(head_redir);
                return NULL;
            }
            if (!head_redir) {
                head_redir = r;
                tail_redir = r;
            } else {
                tail_redir->next = r;
                tail_redir = r;
            }
        } else if (token_stream_match(stream, TOKEN_WORD)) {
            Token *tok = token_stream_peek(stream);
            if (argc == 0 && tok->plain) {
                if (is_unsupported_keyword(tok->value)) {
                    if (error_msg && !*error_msg) {
                        char buf[128];
                        snprintf(buf, sizeof(buf), "unsupported keyword '%s'", tok->value);
                        *error_msg = safe_strdup(buf);
                    }
                    for (int i = 0; i < argc; i++) free(argv[i]);
                    free(argv);
                    redirection_free(head_redir);
                    return NULL;
                }
                if (is_assignment_word(tok->value)) {
                    if (error_msg && !*error_msg) {
                        *error_msg = safe_strdup("variable assignments are not supported");
                    }
                    for (int i = 0; i < argc; i++) free(argv[i]);
                    free(argv);
                    redirection_free(head_redir);
                    return NULL;
                }
            }
            token_stream_next(stream);
            if ((size_t)argc + 2 > argv_cap) {
                argv_cap *= 2;
                argv = safe_realloc(argv, argv_cap * sizeof(char *));
            }
            argv[argc++] = safe_strdup(tok->value);
            argv[argc] = NULL;
        } else {
            break;
        }
    }

    // Must have at least one word according to the grammar:
    // simple = { redirection } , word , { word | redirection } ;
    if (argc == 0) {
        for (int i = 0; i < argc; i++) free(argv[i]);
        free(argv);
        redirection_free(head_redir);
        Token *tok = token_stream_peek(stream);
        set_syntax_error(error_msg, tok);
        return NULL;
    }

    argv[argc] = NULL;
    return ast_create_simple(argv, argc, head_redir);
}

static AstNode *parse_subshell(TokenStream *stream, char **error_msg) {
    token_stream_consume(stream, TOKEN_LPAREN, NULL);
    skip_newlines(stream);

    AstNode *sub_list = parse_list(stream, error_msg);
    if (!sub_list) {
        if (error_msg && !*error_msg) {
            set_syntax_error(error_msg, token_stream_peek(stream));
        }
        return NULL;
    }

    skip_newlines(stream);
    if (!token_stream_consume(stream, TOKEN_RPAREN, NULL)) {
        set_syntax_error(error_msg, token_stream_peek(stream));
        ast_free(sub_list);
        return NULL;
    }

    Redirection *redirs = parse_redirections(stream, error_msg);
    if (error_msg && *error_msg) {
        ast_free(sub_list);
        return NULL;
    }

    return ast_create_subshell(sub_list, redirs);
}

static AstNode *parse_command(TokenStream *stream, char **error_msg) {
    if (token_stream_match(stream, TOKEN_LPAREN)) {
        return parse_subshell(stream, error_msg);
    }
    return parse_simple(stream, error_msg);
}

static AstNode *parse_pipeline(TokenStream *stream, char **error_msg) {
    AstNode *first = parse_command(stream, error_msg);
    if (!first) return NULL;

    if (!token_stream_match(stream, TOKEN_PIPE)) {
        return first;
    }

    size_t cap = 4;
    int count = 0;
    AstNode **cmds = safe_malloc(cap * sizeof(AstNode *));
    cmds[count++] = first;

    while (token_stream_match(stream, TOKEN_PIPE)) {
        token_stream_next(stream); // consume '|'
        skip_newlines(stream);

        AstNode *next_cmd = parse_command(stream, error_msg);
        if (!next_cmd) {
            if (error_msg && !*error_msg) {
                set_syntax_error(error_msg, token_stream_peek(stream));
            }
            for (int i = 0; i < count; i++) ast_free(cmds[i]);
            free(cmds);
            return NULL;
        }

        if ((size_t)count + 1 > cap) {
            cap *= 2;
            cmds = safe_realloc(cmds, cap * sizeof(AstNode *));
        }
        cmds[count++] = next_cmd;
    }

    return ast_create_pipeline(cmds, count);
}

static AstNode *parse_and_or(TokenStream *stream, char **error_msg) {
    AstNode *left = parse_pipeline(stream, error_msg);
    if (!left) return NULL;

    while (token_stream_match(stream, TOKEN_AND_IF) || token_stream_match(stream, TOKEN_OR_IF)) {
        TokenKind op = token_stream_next(stream)->kind;
        skip_newlines(stream);

        AstNode *right = parse_pipeline(stream, error_msg);
        if (!right) {
            if (error_msg && !*error_msg) {
                set_syntax_error(error_msg, token_stream_peek(stream));
            }
            ast_free(left);
            return NULL;
        }

        left = ast_create_and_or(left, (op == TOKEN_AND_IF ? AND_OR_AND : AND_OR_OR), right);
    }

    return left;
}

static AstNode *parse_list(TokenStream *stream, char **error_msg) {
    skip_newlines(stream);
    if (token_stream_match(stream, TOKEN_EOF) || token_stream_match(stream, TOKEN_RPAREN)) {
        return NULL;
    }

    AstNode *first = parse_and_or(stream, error_msg);
    if (!first) return NULL;

    size_t cap = 4;
    int count = 0;
    ListItem *items = safe_malloc(cap * sizeof(ListItem));

    items[count].node = first;
    items[count].background = false;
    count++;

    while (token_stream_match(stream, TOKEN_SEMICOLON) ||
           token_stream_match(stream, TOKEN_AND) ||
           token_stream_match(stream, TOKEN_NEWLINE)) {
        TokenKind delim = token_stream_next(stream)->kind;
        if (delim == TOKEN_AND) {
            items[count - 1].background = true;
        }

        skip_newlines(stream);
        if (delim != TOKEN_NEWLINE &&
            (token_stream_match(stream, TOKEN_SEMICOLON) ||
             token_stream_match(stream, TOKEN_AND))) {
            set_syntax_error(error_msg, token_stream_peek(stream));
            for (int i = 0; i < count; i++) ast_free(items[i].node);
            free(items);
            return NULL;
        }

        if (token_stream_match(stream, TOKEN_EOF) || token_stream_match(stream, TOKEN_RPAREN)) {
            break;
        }

        AstNode *next_and_or = parse_and_or(stream, error_msg);
        if (!next_and_or) {
            if (error_msg && *error_msg) {
                for (int i = 0; i < count; i++) ast_free(items[i].node);
                free(items);
                return NULL;
            }
            break;
        }

        if ((size_t)count + 1 > cap) {
            cap *= 2;
            items = safe_realloc(items, cap * sizeof(ListItem));
        }
        items[count].node = next_and_or;
        items[count].background = false;
        count++;
    }

    return ast_create_list(items, count);
}

AstNode *parser_parse(TokenStream *stream, char **error_msg) {
    if (error_msg) *error_msg = NULL;
    if (!stream) return NULL;

    skip_newlines(stream);
    if (token_stream_match(stream, TOKEN_EOF)) {
        return NULL;
    }

    AstNode *root = parse_list(stream, error_msg);
    if (!root) {
        return NULL;
    }

    skip_newlines(stream);
    if (!token_stream_match(stream, TOKEN_EOF)) {
        Token *tok = token_stream_peek(stream);
        set_syntax_error(error_msg, tok);
        ast_free(root);
        return NULL;
    }

    return root;
}
