#include "common.h"
#include "lexer.h"
#include "ast.h"
#include "parser.h"
#include "exec.h"
#include "builtin.h"
#include "jobs.h"
#include "signals.h"
#include "line_edit.h"

static char *read_all_stdin(void) {
    size_t cap = 1024;
    size_t len = 0;
    char *buf = safe_malloc(cap);

    char temp[512];
    ssize_t n;
    while ((n = read(STDIN_FILENO, temp, sizeof(temp))) > 0) {
        if (len + (size_t)n + 1 > cap) {
            cap = (cap + (size_t)n) * 2;
            buf = safe_realloc(buf, cap);
        }
        memcpy(buf + len, temp, n);
        len += n;
    }
    buf[len] = '\0';
    return buf;
}

static bool ends_with_backslash(const char *s) {
    if (!s) return false;
    size_t len = strlen(s);
    if (len == 0) return false;
    size_t slashes = 0;
    while (len > 0 && s[len - 1] == '\\') {
        slashes++;
        len--;
    }
    return (slashes % 2) != 0;
}

static int run_string(const char *input, bool is_interactive) {
    char *error_msg = NULL;
    TokenStream *tokens = lexer_tokenize(input, &error_msg);
    if (!tokens) {
        mysh_error(NULL, "%s", error_msg ? error_msg : "lexical error");
        if (error_msg) free(error_msg);
        g_last_status = STATUS_SYNTAX_ERROR;
        if (!is_interactive) exit(STATUS_SYNTAX_ERROR);
        return STATUS_SYNTAX_ERROR;
    }

    AstNode *ast = parser_parse(tokens, &error_msg);
    if (error_msg) {
        mysh_error(NULL, "%s", error_msg);
        free(error_msg);
        token_stream_free(tokens);
        g_last_status = STATUS_SYNTAX_ERROR;
        if (!is_interactive) exit(STATUS_SYNTAX_ERROR);
        return STATUS_SYNTAX_ERROR;
    }

    if (!ast) {
        token_stream_free(tokens);
        return g_last_status;
    }

    int ret = exec_node(ast);
    g_last_status = ret;

    ast_free(ast);
    token_stream_free(tokens);
    return ret;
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
                command_str = argv[i + 1];
                i++;
            } else {
                mysh_error(NULL, "-c requires an argument");
                return STATUS_SYNTAX_ERROR;
            }
        }
    }

    // Handle --dump-tokens
    if (dump_tokens) {
        char *input = NULL;
        if (command_str) {
            input = safe_strdup(command_str);
        } else {
            input = read_all_stdin();
        }

        char *error_msg = NULL;
        TokenStream *tokens = lexer_tokenize(input, &error_msg);
        free(input);
        if (!tokens) {
            mysh_error(NULL, "%s", error_msg ? error_msg : "lexical error");
            if (error_msg) free(error_msg);
            return STATUS_SYNTAX_ERROR;
        }
        lexer_dump_tokens(tokens);
        token_stream_free(tokens);
        return 0;
    }

    // Handle --dump-ast
    if (dump_ast) {
        char *input = NULL;
        if (command_str) {
            input = safe_strdup(command_str);
        } else {
            input = read_all_stdin();
        }

        char *error_msg = NULL;
        TokenStream *tokens = lexer_tokenize(input, &error_msg);
        if (!tokens) {
            mysh_error(NULL, "%s", error_msg ? error_msg : "lexical error");
            if (error_msg) free(error_msg);
            free(input);
            return STATUS_SYNTAX_ERROR;
        }

        AstNode *ast = parser_parse(tokens, &error_msg);
        free(input);
        token_stream_free(tokens);
        if (error_msg) {
            mysh_error(NULL, "%s", error_msg);
            free(error_msg);
            return STATUS_SYNTAX_ERROR;
        }

        ast_dump(ast);
        ast_free(ast);
        return 0;
    }

    // Initialize job control & line editing
    jobs_init();
    line_edit_init();
    atexit(line_edit_cleanup);

    // If -c is given, execute non-interactively
    if (command_str) {
        g_is_interactive = false;
        int status = run_string(command_str, false);
        return status;
    }

    // Check whether standard input is connected to a terminal
    if (!isatty(STDIN_FILENO)) {
        g_is_interactive = false;
        char *line = NULL;
        size_t cap = 0;
        ssize_t nread;
        while ((nread = getline(&line, &cap, stdin)) != -1) {
            if (nread > 0 && line[nread - 1] == '\n') {
                line[nread - 1] = '\0';
            }
            run_string(line, false);
        }
        if (line) free(line);
        return g_last_status;
    }

    // Interactive mode
    g_is_interactive = true;

    // Ignore signals first so tcsetpgrp does not suspend the shell with SIGTTOU
    signals_init_shell();

    // Put shell into its own process group and make it foreground
    g_shell_pgid = getpid();
    setpgid(g_shell_pgid, g_shell_pgid);
    tcsetpgrp(STDIN_FILENO, g_shell_pgid);
    tcgetattr(STDIN_FILENO, &g_shell_tmodes);

    while (1) {
        jobs_notify_and_cleanup();

        char *line = line_edit_read("mysh$ ");
        if (!line) {
            // EOF (Ctrl-D)
            if (jobs_has_stopped()) {
                fprintf(stderr, "mysh: there are stopped jobs.\n");
                continue;
            }
            printf("exit\n");
            break;
        }

        // Handle line continuations with secondary prompt '> '
        while (ends_with_backslash(line)) {
            size_t llen = strlen(line);
            line[llen - 1] = '\0'; // strip trailing '\'

            char *cont = line_edit_read("> ");
            if (!cont) break;

            size_t new_len = strlen(line) + strlen(cont) + 1;
            line = safe_realloc(line, new_len);
            strcat(line, cont);
            free(cont);
        }

        if (*line) {
            run_string(line, true);
        }
        free(line);
    }

    return g_last_status;
}
