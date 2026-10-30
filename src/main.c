#include "common.h"
#include "lexer.h"
#include "ast.h"
#include "parser.h"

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

static int process_string(const char *input, bool dump_tokens, bool dump_ast, bool is_interactive) {
    char *error_msg = NULL;
    TokenStream *tokens = lexer_tokenize(input, &error_msg);
    if (!tokens) {
        mysh_error(NULL, "%s", error_msg ? error_msg : "lexical error");
        if (error_msg) free(error_msg);
        if (!is_interactive) exit(STATUS_SYNTAX_ERROR);
        return STATUS_SYNTAX_ERROR;
    }

    if (dump_tokens) {
        lexer_dump_tokens(tokens);
        token_stream_free(tokens);
        return 0;
    }

    AstNode *ast = parser_parse(tokens, &error_msg);
    if (error_msg) {
        mysh_error(NULL, "%s", error_msg);
        free(error_msg);
        token_stream_free(tokens);
        if (!is_interactive) exit(STATUS_SYNTAX_ERROR);
        return STATUS_SYNTAX_ERROR;
    }

    if (!ast) {
        token_stream_free(tokens);
        return 0;
    }

    if (dump_ast || is_interactive) {
        ast_dump(ast);
    }

    ast_free(ast);
    token_stream_free(tokens);
    return 0;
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

    // 1. If command is passed via -c
    if (command_str) {
        // If neither --dump-tokens nor --dump-ast is passed, default to --dump-ast for -c
        bool d_ast = dump_ast || (!dump_tokens && !dump_ast);
        return process_string(command_str, dump_tokens, d_ast, false);
    }

    // 2. Non-interactive stdin (e.g. piped input or redirected from file)
    if (!isatty(STDIN_FILENO)) {
        char *input = read_all_stdin();
        bool d_ast = dump_ast || (!dump_tokens && !dump_ast);
        int ret = process_string(input, dump_tokens, d_ast, false);
        free(input);
        return ret;
    }

    // 3. Interactive REPL (reading line-by-line)
    char *line = NULL;
    size_t cap = 0;
    int last_status = 0;

    while (1) {
        printf("mysh$ ");
        fflush(stdout);

        ssize_t nread = getline(&line, &cap, stdin);
        if (nread == -1) {
            // EOF (Ctrl-D)
            printf("exit\n");
            break;
        }

        if (nread > 0 && line[nread - 1] == '\n') {
            line[nread - 1] = '\0';
        }

        // Handle line continuations with secondary prompt '> '
        while (ends_with_backslash(line)) {
            size_t llen = strlen(line);
            line[llen - 1] = '\0'; // strip trailing '\'

            printf("> ");
            fflush(stdout);

            char *cont = NULL;
            size_t cont_cap = 0;
            ssize_t cont_read = getline(&cont, &cont_cap, stdin);
            if (cont_read == -1) {
                if (cont) free(cont);
                break;
            }
            if (cont_read > 0 && cont[cont_read - 1] == '\n') {
                cont[cont_read - 1] = '\0';
            }

            size_t new_len = strlen(line) + strlen(cont) + 1;
            line = safe_realloc(line, new_len);
            strcat(line, cont);
            free(cont);
        }

        if (*line) {
            last_status = process_string(line, dump_tokens, dump_ast, true);
        }
    }

    if (line) free(line);
    return last_status;
}
