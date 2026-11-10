/*
 * common.c - Memory allocation wrappers, unified error formatting,
 * and EINTR-safe POSIX system call wrappers.
 */
#include "common.h"

void *safe_malloc(size_t size) {
    void *ptr = malloc(size > 0 ? size : 1);
    if (!ptr) {
        fprintf(stderr, "mysh: out of memory\n");
        exit(STATUS_ERROR);
    }
    return ptr;
}

void *safe_realloc(void *ptr, size_t size) {
    void *new_ptr = realloc(ptr, size > 0 ? size : 1);
    if (!new_ptr) {
        fprintf(stderr, "mysh: out of memory\n");
        exit(STATUS_ERROR);
    }
    return new_ptr;
}

char *safe_strdup(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s) + 1;
    char *res = safe_malloc(len);
    memcpy(res, s, len);
    return res;
}

void mysh_error(const char *cmd, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    if (cmd && *cmd) {
        fprintf(stderr, "mysh: %s: ", cmd);
    } else {
        fprintf(stderr, "mysh: ");
    }
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

void mysh_syserror(const char *cmd) {
    mysh_error(cmd, "%s", strerror(errno));
}

ssize_t read_eintr(int fd, void *buf, size_t count) {
    ssize_t n;
    do {
        n = read(fd, buf, count);
    } while (n < 0 && errno == EINTR);
    return n;
}

ssize_t write_eintr(int fd, const void *buf, size_t count) {
    ssize_t n;
    do {
        n = write(fd, buf, count);
    } while (n < 0 && errno == EINTR);
    return n;
}

int write_all_eintr(int fd, const void *buf, size_t count) {
    const char *p = (const char *)buf;
    size_t off = 0;
    while (off < count) {
        ssize_t n = write_eintr(fd, p + off, count - off);
        if (n <= 0) return -1;
        off += (size_t)n;
    }
    return 0;
}

int close_eintr(int fd) {
    int rc;
    do {
        rc = close(fd);
    } while (rc < 0 && errno == EINTR);
    return rc;
}

int dup2_eintr(int oldfd, int newfd) {
    int rc;
    do {
        rc = dup2(oldfd, newfd);
    } while (rc < 0 && errno == EINTR);
    return rc;
}
