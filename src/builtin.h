#ifndef BUILTIN_H
#define BUILTIN_H

#include "common.h"
#include "ast.h"

extern int g_last_status;

bool builtin_is_builtin(const char *name);
int builtin_execute(int argc, char **argv, Redirection *redirs);

#endif /* BUILTIN_H */
