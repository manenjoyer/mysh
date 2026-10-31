#ifndef COMMON_H
#define COMMON_H

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <stdarg.h>
#include <ctype.h>

#define STATUS_OK 0
#define STATUS_ERROR 1
#define STATUS_SYNTAX_ERROR 2

void *safe_malloc(size_t size);
void *safe_realloc(void *ptr, size_t size);
char *safe_strdup(const char *s);

void mysh_error(const char *cmd, const char *fmt, ...);

#endif /* COMMON_H */
