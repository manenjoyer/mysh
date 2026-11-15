/*
 * builtin.h - Built-in shell commands interface.
 */
#ifndef BUILTIN_H
#define BUILTIN_H

#include "exec.h"

bool builtin_is_known(const char *name);
int builtin_run(Shell *sh, int argc, char **argv);

#endif /* BUILTIN_H */
