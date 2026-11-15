/*
 * redir.h - I/O redirection handling and file descriptor save/restore
 * for built-in commands.
 */
#ifndef REDIR_H
#define REDIR_H

#include "ast.h"

typedef struct SavedFd {
    int target_fd;
    int saved_fd; /* -1 if target_fd was closed originally */
    struct SavedFd *next;
} SavedFd;

int redir_apply(const Redirection *redirs);
int redir_save(const Redirection *redirs, SavedFd **saved_out);
int redir_restore(SavedFd *saved);

#endif /* REDIR_H */
