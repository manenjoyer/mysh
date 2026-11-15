/*
 * redir.c - POSIX file redirection (<, >, >>) and descriptor save/restore.
 */
#include "redir.h"
#include <fcntl.h>

static int open_eintr(const char *path, int flags, mode_t mode) {
    int fd;
    do {
        fd = open(path, flags, mode);
    } while (fd < 0 && errno == EINTR);
    return fd;
}

static bool has_saved_fd(const SavedFd *head, int target_fd) {
    for (const SavedFd *cur = head; cur; cur = cur->next) {
        if (cur->target_fd == target_fd) return true;
    }
    return false;
}

int redir_save(const Redirection *redirs, SavedFd **saved_out) {
    *saved_out = NULL;
    for (const Redirection *r = redirs; r; r = r->next) {
        int target_fd = (r->type == REDIR_INPUT) ? STDIN_FILENO : STDOUT_FILENO;
        if (has_saved_fd(*saved_out, target_fd)) continue;

        int saved_fd = -1;
        if (fcntl(target_fd, F_GETFD) >= 0) {
            do {
                saved_fd = fcntl(target_fd, F_DUPFD_CLOEXEC, 10);
            } while (saved_fd < 0 && errno == EINTR);
            if (saved_fd < 0) {
                mysh_syserror("fcntl");
                redir_restore(*saved_out);
                *saved_out = NULL;
                return -1;
            }
        } else if (errno != EBADF) {
            mysh_syserror("fcntl");
            redir_restore(*saved_out);
            *saved_out = NULL;
            return -1;
        }

        SavedFd *node = safe_malloc(sizeof(SavedFd));
        node->target_fd = target_fd;
        node->saved_fd = saved_fd;
        node->next = *saved_out;
        *saved_out = node;
    }
    return 0;
}

int redir_restore(SavedFd *saved) {
    int rc = 0;
    while (saved) {
        SavedFd *next = saved->next;
        if (saved->saved_fd >= 0) {
            if (dup2_eintr(saved->saved_fd, saved->target_fd) < 0) {
                mysh_syserror("dup2");
                rc = -1;
            }
            if (close_eintr(saved->saved_fd) < 0) {
                mysh_syserror("close");
                rc = -1;
            }
        } else {
            close_eintr(saved->target_fd);
        }
        free(saved);
        saved = next;
    }
    return rc;
}

int redir_apply(const Redirection *redirs) {
    for (const Redirection *r = redirs; r; r = r->next) {
        int target_fd;
        int fd;

        if (r->type == REDIR_INPUT) {
            target_fd = STDIN_FILENO;
            fd = open_eintr(r->filename, O_RDONLY, 0);
        } else if (r->type == REDIR_OUTPUT) {
            target_fd = STDOUT_FILENO;
            fd = open_eintr(r->filename, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        } else {
            target_fd = STDOUT_FILENO;
            fd = open_eintr(r->filename, O_WRONLY | O_CREAT | O_APPEND, 0666);
        }

        if (fd < 0) {
            mysh_syserror(r->filename);
            return -1;
        }

        if (fd != target_fd) {
            if (dup2_eintr(fd, target_fd) < 0) {
                mysh_syserror(r->filename);
                close_eintr(fd);
                return -1;
            }
            if (close_eintr(fd) < 0) {
                mysh_syserror(r->filename);
                return -1;
            }
        }
    }
    return 0;
}
