/*
 * signals.c - Signal configuration for interactive/non-interactive shell,
 * async-signal-safe SIGCHLD flag handling, and child signal restoration.
 */
#include "signals.h"
#include <signal.h>

static volatile sig_atomic_t g_chld_pending = 0;

static void sigchld_handler(int signo) {
    (void)signo;
    int saved_errno = errno;
    g_chld_pending = 1;
    errno = saved_errno;
}

static int set_signal(int sig, void (*handler)(int), int flags) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = flags;
    return sigaction(sig, &sa, NULL);
}

int signals_init(bool interactive) {
    if (interactive) {
        const int ignored[] = {SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU};
        for (size_t i = 0; i < sizeof(ignored) / sizeof(ignored[0]); i++) {
            if (set_signal(ignored[i], SIG_IGN, 0) < 0) {
                mysh_syserror("sigaction");
                return -1;
            }
        }
    }
    if (set_signal(SIGCHLD, sigchld_handler, SA_RESTART) < 0) {
        mysh_syserror("sigaction");
        return -1;
    }
    return 0;
}

int signals_restore_child(void) {
    const int defaults[] = {SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU, SIGCHLD, SIGPIPE};
    for (size_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++) {
        if (set_signal(defaults[i], SIG_DFL, 0) < 0) {
            return -1;
        }
    }
    sigset_t empty;
    sigemptyset(&empty);
    if (sigprocmask(SIG_SETMASK, &empty, NULL) < 0) {
        return -1;
    }
    return 0;
}

bool signals_consume_chld(void) {
    if (!g_chld_pending) return false;
    g_chld_pending = 0;
    return true;
}
