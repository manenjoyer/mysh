/*
 * common.h - Common definitions, memory allocation wrappers, error reporting,
 * and EINTR-safe POSIX I/O helpers for mysh.
 */
#ifndef COMMON_H
#define COMMON_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define STATUS_OK 0
#define STATUS_ERROR 1
#define STATUS_SYNTAX_ERROR 2
#define STATUS_CANNOT_EXEC 126
#define STATUS_NOT_FOUND 127

void *safe_malloc(size_t size);
void *safe_realloc(void *ptr, size_t size);
char *safe_strdup(const char *s);

void mysh_error(const char *cmd, const char *fmt, ...);
void mysh_syserror(const char *cmd);

ssize_t read_eintr(int fd, void *buf, size_t count);
ssize_t write_eintr(int fd, const void *buf, size_t count);
int write_all_eintr(int fd, const void *buf, size_t count);
int close_eintr(int fd);
int dup2_eintr(int oldfd, int newfd);

#endif /* COMMON_H */
