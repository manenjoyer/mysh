#ifndef REDIR_H
#define REDIR_H

#include "common.h"
#include "ast.h"

/*
 * Applies redirections in order.
 * If saved_stdin/saved_stdout are non-NULL, saves original standard file descriptors
 * so they can be restored later using redir_restore.
 * Returns 0 on success, -1 on failure (prints error message to stderr).
 */
int redir_apply(Redirection *redirs, int *saved_stdin, int *saved_stdout);
void redir_restore(int saved_stdin, int saved_stdout);

#endif /* REDIR_H */
