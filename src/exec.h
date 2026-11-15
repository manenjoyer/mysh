/*
 * exec.h - Shell execution state and AST executor interface.
 */
#ifndef EXEC_H
#define EXEC_H

#include "ast.h"
#include "jobs.h"

typedef struct {
    Jobs jobs;
    int status;
    bool exiting;
    int exit_code;
    bool exit_warned;
} Shell;

int execute(Shell *sh, const AstNode *node);

#endif /* EXEC_H */
