#include "common.h"

void *safe_malloc(size_t size) {
    void *ptr = malloc(size);
    if (!ptr && size > 0) {
        fprintf(stderr, "mysh: out of memory\n");
        exit(1);
    }
    return ptr;
}

void *safe_realloc(void *ptr, size_t size) {
    void *new_ptr = realloc(ptr, size);
    if (!new_ptr && size > 0) {
        fprintf(stderr, "mysh: out of memory\n");
        exit(1);
    }
    return new_ptr;
}

char *safe_strdup(const char *s) {
    if (!s) return NULL;
    char *res = strdup(s);
    if (!res) {
        fprintf(stderr, "mysh: out of memory\n");
        exit(1);
    }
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
    fprintf(stderr, "\n");
    va_end(ap);
}

void mysh_error_system(const char *cmd, const char *target) {
    const char *err = strerror(errno);
    if (target && *target) {
        if (cmd && *cmd) {
            fprintf(stderr, "mysh: %s: %s: %s\n", cmd, target, err);
        } else {
            fprintf(stderr, "mysh: %s: %s\n", target, err);
        }
    } else {
        if (cmd && *cmd) {
            fprintf(stderr, "mysh: %s: %s\n", cmd, err);
        } else {
            fprintf(stderr, "mysh: %s\n", err);
        }
    }
}
