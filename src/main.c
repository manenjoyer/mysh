/*
 * main.c - Entry point, CLI argument parsing (-c, --dump-tokens, --dump-ast),
 * interactive REPL, and unbuffered non-interactive stdin command loop.
 */
#include "ast.h"
#include "common.h"
#include "exec.h"
#include "jobs.h"
#include "lexer.h"
#include "parser.h"
#include "signals.h"

static bool ends_with_unescaped_backslash(const char *s) {
    if (!s) return false;
    size_t len = strlen(s);
    size_t slashes = 0;
    while (len > 0 && s[len - 1] == '\\') {
        slashes++;
        len--;
    }
    return (slashes % 2) != 0;
}

static char *read_fd_line(int fd, bool *eof_out) {
    *eof_out = false;
    size_t cap = 128;
    size_t len = 0;
    char *buf = safe_malloc(cap);

    while (true) {
        char ch;
        ssize_t n = read_eintr(fd, &ch, 1);
        if (n < 0) {
            mysh_syserror("read");
            free(buf);
            *eof_out = true;
            return NULL;
        }
        if (n == 0) {
            if (len == 0) {
                free(buf);
                *eof_out = true;
                return NULL;
            }
            break;
        }
        if (ch == '\n') {
            break;
        }
        if (len + 2 > cap) {
            cap *= 2;
            buf = safe_realloc(buf, cap);
        }
        buf[len++] = ch;
    }

    buf[len] = '\0';
    return buf;
}

static char *read_logical_line(bool interactive, bool *eof_out) {
    if (interactive) {
        fputs("mysh$ ", stderr);
        fflush(stderr);
    }

    char *line = read_fd_line(STDIN_FILENO, eof_out);
    if (!line) return NULL;

    while (ends_with_unescaped_backslash(line)) {
        size_t llen = strlen(line);
        line[llen - 1] = '\0';
        if (interactive) {
            fputs("> ", stderr);
            fflush(stderr);
        }
        bool cont_eof = false;
        char *cont = read_fd_line(STDIN_FILENO, &cont_eof);
        if (!cont) break;

        size_t clen = strlen(cont);
        line = safe_realloc(line, llen + clen + 1);
        memcpy(line + llen - 1, cont, clen + 1);
        free(cont);
    }

    return line;
}

static int run_input(Shell *sh, const char *input, bool dump_tokens, bool dump_ast,
                     bool *syntax_err_out) {
    if (syntax_err_out) *syntax_err_out = false;
    char *err = NULL;
    TokenStream *tokens = lexer_tokenize(input, &err);
    if (!tokens) {
        mysh_error(NULL, "%s", err ? err : "lexical error");
        free(err);
        sh->status = STATUS_SYNTAX_ERROR;
        if (syntax_err_out) *syntax_err_out = true;
        return STATUS_SYNTAX_ERROR;
    }

    if (dump_tokens) {
        lexer_dump_tokens(tokens);
        token_stream_free(tokens);
        sh->status = STATUS_OK;
        return STATUS_OK;
    }

    AstNode *ast = parser_parse(tokens, &err);
    if (err) {
        mysh_error(NULL, "%s", err);
        free(err);
        token_stream_free(tokens);
        sh->status = STATUS_SYNTAX_ERROR;
        if (syntax_err_out) *syntax_err_out = true;
        return STATUS_SYNTAX_ERROR;
    }

    if (!ast) {
        token_stream_free(tokens);
        return sh->status;
    }

    if (dump_ast) {
        ast_dump(ast);
        ast_free(ast);
        token_stream_free(tokens);
        sh->status = STATUS_OK;
        return STATUS_OK;
    }

    int st = execute(sh, ast);
    ast_free(ast);
    token_stream_free(tokens);
    return st;
}

int main(int argc, char **argv) {
    bool dump_tokens = false;
    bool dump_ast = false;
    const char *command_str = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dump-tokens") == 0) {
            dump_tokens = true;
        } else if (strcmp(argv[i], "--dump-ast") == 0) {
            dump_ast = true;
        } else if (strcmp(argv[i], "-c") == 0) {
            if (i + 1 < argc) {
                command_str = argv[++i];
            } else {
                mysh_error(NULL, "-c requires an argument");
                return STATUS_SYNTAX_ERROR;
            }
        } else {
            mysh_error(NULL, "unsupported argument '%s'", argv[i]);
            return STATUS_SYNTAX_ERROR;
        }
    }

    bool interactive = (!command_str && !dump_tokens && !dump_ast && isatty(STDIN_FILENO));

    Shell sh;
    memset(&sh, 0, sizeof(sh));
    if (signals_init(interactive) < 0) {
        return STATUS_ERROR;
    }
    if (jobs_init(&sh.jobs, interactive) < 0) {
        return STATUS_ERROR;
    }

    if (command_str) {
        int st = run_input(&sh, command_str, dump_tokens, dump_ast, NULL);
        jobs_destroy(&sh.jobs, false);
        return sh.exiting ? sh.exit_code : st;
    }

    while (!sh.exiting) {
        if (interactive) {
            jobs_notify(&sh.jobs);
        }

        bool eof = false;
        char *line = read_logical_line(interactive, &eof);
        if (!line) {
            if (interactive) {
                fputc('\n', stderr);
            }
            break;
        }

        if (*line != '\0') {
            bool syntax_err = false;
            run_input(&sh, line, dump_tokens, dump_ast, &syntax_err);
            if (!interactive && syntax_err) {
                free(line);
                jobs_destroy(&sh.jobs, false);
                return STATUS_SYNTAX_ERROR;
            }
        }
        free(line);
    }

    int final_code = sh.exiting ? sh.exit_code : sh.status;
    jobs_destroy(&sh.jobs, false);
    return final_code;
}
