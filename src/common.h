#ifndef COMMON_H
#define COMMON_H

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <signal.h>
#include <termios.h>
#include <dirent.h>
#include <stdarg.h>
#include <ctype.h>

#define STATUS_OK 0
#define STATUS_ERROR 1
#define STATUS_SYNTAX_ERROR 2
#define STATUS_CANNOT_EXEC 126
#define STATUS_CMD_NOT_FOUND 127
#define STATUS_FATAL_SIG 128

void *safe_malloc(size_t size);
void *safe_realloc(void *ptr, size_t size);
char *safe_strdup(const char *s);

void mysh_error(const char *cmd, const char *fmt, ...);
void mysh_error_system(const char *cmd, const char *target);

#endif /* COMMON_H */
