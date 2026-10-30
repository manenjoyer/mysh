#include "redir.h"

int redir_apply(Redirection *redirs, int *saved_stdin, int *saved_stdout) {
    if (saved_stdin && *saved_stdin == -1) {
        *saved_stdin = dup(STDIN_FILENO);
        if (*saved_stdin != -1) {
            fcntl(*saved_stdin, F_SETFD, FD_CLOEXEC);
        }
    }
    if (saved_stdout && *saved_stdout == -1) {
        *saved_stdout = dup(STDOUT_FILENO);
        if (*saved_stdout != -1) {
            fcntl(*saved_stdout, F_SETFD, FD_CLOEXEC);
        }
    }

    Redirection *curr = redirs;
    while (curr) {
        int fd = -1;
        if (curr->type == REDIR_INPUT) {
            fd = open(curr->filename, O_RDONLY);
            if (fd < 0) {
                mysh_error_system(NULL, curr->filename);
                return -1;
            }
            if (dup2(fd, STDIN_FILENO) < 0) {
                mysh_error_system(NULL, "dup2 stdin");
                close(fd);
                return -1;
            }
            close(fd);
        } else if (curr->type == REDIR_OUTPUT) {
            fd = open(curr->filename, O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (fd < 0) {
                mysh_error_system(NULL, curr->filename);
                return -1;
            }
            if (dup2(fd, STDOUT_FILENO) < 0) {
                mysh_error_system(NULL, "dup2 stdout");
                close(fd);
                return -1;
            }
            close(fd);
        } else if (curr->type == REDIR_APPEND) {
            fd = open(curr->filename, O_WRONLY | O_CREAT | O_APPEND, 0666);
            if (fd < 0) {
                mysh_error_system(NULL, curr->filename);
                return -1;
            }
            if (dup2(fd, STDOUT_FILENO) < 0) {
                mysh_error_system(NULL, "dup2 stdout");
                close(fd);
                return -1;
            }
            close(fd);
        }
        curr = curr->next;
    }

    return 0;
}

void redir_restore(int saved_stdin, int saved_stdout) {
    if (saved_stdin != -1) {
        dup2(saved_stdin, STDIN_FILENO);
        close(saved_stdin);
    }
    if (saved_stdout != -1) {
        dup2(saved_stdout, STDOUT_FILENO);
        close(saved_stdout);
    }
}
