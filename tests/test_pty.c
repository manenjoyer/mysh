#define _XOPEN_SOURCE 700
#include "test_common.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    pid_t pid;
    int fd;
    char pending[16384];
    char last[16384];
} Terminal;

static void expect(Terminal *t, const char *needle) {
    struct timespec start, now;
    require(clock_gettime(CLOCK_MONOTONIC, &start) == 0, "clock");
    for (;;) {
        char *match = strstr(t->pending, needle);
        if (match) {
            size_t length = (size_t)(match - t->pending) + strlen(needle);
            memcpy(t->last, t->pending, length);
            t->last[length] = '\0';
            memmove(t->pending, t->pending + length, strlen(t->pending + length) + 1);
            return;
        }
        require(clock_gettime(CLOCK_MONOTONIC, &now) == 0, "clock");
        if (now.tv_sec - start.tv_sec >= 8) {
            fprintf(stderr, "Expected [%s], received [%s]\n", needle, t->pending);
            fprintf(stderr, "Previous chunk: [%s]\n", t->last);
            kill(t->pid, SIGKILL);
            require(0, "PTY timeout");
        }
        struct pollfd pfd = {t->fd, POLLIN, 0};
        int ready = poll(&pfd, 1, 100);
        if (ready < 0 && errno == EINTR) continue;
        require(ready >= 0, "poll PTY");
        if (!ready) continue;

        size_t used = strlen(t->pending);
        require(used + 1 < sizeof(t->pending), "PTY output overflow");
        ssize_t n = read(t->fd, t->pending + used, sizeof(t->pending) - used - 1);
        if (n < 0 && errno == EINTR) continue;
        require(n > 0, "PTY closed unexpectedly");
        t->pending[used + (size_t)n] = '\0';
    }
}

static Terminal open_terminal(const char *path) {
    Terminal t = {0};
    t.fd = posix_openpt(O_RDWR | O_NOCTTY);
    require(t.fd >= 0, "posix_openpt");
    require(grantpt(t.fd) == 0 && unlockpt(t.fd) == 0, "grantpt/unlockpt");
    char *name = ptsname(t.fd);
    require(name != NULL, "ptsname");
    require(fflush(NULL) == 0, "fflush");

    t.pid = fork();
    require(t.pid >= 0, "fork PTY");
    if (t.pid == 0) {
        if (setsid() < 0) _exit(125);
        int slave = open(name, O_RDWR);
        if (slave < 0 || dup2(slave, 0) < 0 || dup2(slave, 1) < 0 || dup2(slave, 2) < 0) {
            _exit(125);
        }
        close(slave);
        close(t.fd);
        close_extra_fds();
        execl(path, path, (char *)NULL);
        _exit(127);
    }
    expect(&t, "mysh$ ");
    return t;
}

static void command(Terminal *t, const char *s) {
    write_all(t->fd, s);
    write_all(t->fd, "\n");
    expect(t, "\r\n");
    expect(t, "mysh$ ");
}

static void contains_at(const Terminal *t, const char *s, int line) {
    if (!strstr(t->last, s)) {
        fprintf(stderr, "Line %d: Expected [%s] in [%s]\n", line, s, t->last);
    }
    require(strstr(t->last, s) != NULL, "terminal output mismatch");
}
#define contains(t, s) contains_at((t), (s), __LINE__)

static void close_terminal(Terminal *t) {
    if (t->pid) {
        write_all(t->fd, "exit 0\nexit 0\n");
        require(wait_timeout(t->pid, 8) == 0, "PTY shell exit");
    }
    require(close(t->fd) == 0, "close PTY");
}

static void test_stop_bg_fg_sigint(const char *path) {
    Terminal t = open_terminal(path);
    write_all(t.fd, "sleep 20 | cat\n");
    expect(&t, "\r\n");
    sleep_ms(150);
    write_all(t.fd, "\032"); /* Ctrl-Z */
    expect(&t, "mysh$ ");
    contains(&t, "Stopped");

    command(&t, "jobs");
    contains(&t, "Stopped");
    contains(&t, "+");

    command(&t, "bg %+");
    contains(&t, "Running");

    command(&t, "jobs");
    contains(&t, "Running");

    write_all(t.fd, "fg %+\n");
    expect(&t, "\r\n");
    sleep_ms(150);
    write_all(t.fd, "\003"); /* Ctrl-C */
    expect(&t, "mysh$ ");

    command(&t, "jobs");
    require(strstr(t.last, "Running") == NULL && strstr(t.last, "Stopped") == NULL,
            "job should be gone after Ctrl-C");

    close_terminal(&t);
}

static void test_markers_and_specifiers(const char *path) {
    Terminal t = open_terminal(path);

    write_all(t.fd, "sleep 20\n");
    expect(&t, "\r\n");
    sleep_ms(120);
    write_all(t.fd, "\032");
    expect(&t, "mysh$ ");

    write_all(t.fd, "sleep 21\n");
    expect(&t, "\r\n");
    sleep_ms(120);
    write_all(t.fd, "\032");
    expect(&t, "mysh$ ");

    command(&t, "jobs");
    contains(&t, "[1]-");
    contains(&t, "[2]+");

    command(&t, "kill -TERM %1");
    command(&t, "kill -TERM %-");
    command(&t, "kill -TERM %+");
    command(&t, "jobs");
    require(strstr(t.last, "Stopped") == NULL, "all killed jobs cleaned up");

    close_terminal(&t);
}

static void test_exit_warning_and_bg_notify(const char *path) {
    Terminal t = open_terminal(path);

    command(&t, "sleep 0.05 &");
    contains(&t, "[1]");
    sleep_ms(150);
    command(&t, "echo check_notify");
    contains(&t, "Done");

    write_all(t.fd, "sleep 20\n");
    expect(&t, "\r\n");
    sleep_ms(120);
    write_all(t.fd, "\032");
    expect(&t, "mysh$ ");

    command(&t, "exit");
    contains(&t, "There are stopped jobs.");

    write_all(t.fd, "exit 42\n");
    require(wait_timeout(t.pid, 8) == 42, "second exit must terminate with 42");
    t.pid = 0;
    close_terminal(&t);
}

static void test_eof_and_syntax_recovery(const char *path) {
    Terminal t = open_terminal(path);

    command(&t, "echo ok | ");
    contains(&t, "mysh:");
    command(&t, "echo alive");
    contains(&t, "alive");

    write_all(t.fd, "echo line1\\\n");
    expect(&t, "> ");
    write_all(t.fd, "line2\n");
    expect(&t, "mysh$ ");
    contains(&t, "line1line2");

    write_all(t.fd, "\004"); /* Ctrl-D */
    require(wait_timeout(t.pid, 8) == 0, "Ctrl-D EOF exit");
    t.pid = 0;
    close_terminal(&t);
}

int main(int argc, char **argv) {
    int repeats = (argc == 2) ? atoi(argv[1]) : 1;
    require(repeats >= 1, "repeats >= 1");

    char *path = shell_path();
    for (int i = 0; i < repeats; i++) {
        test_stop_bg_fg_sigint(path);
        test_markers_and_specifiers(path);
        test_exit_warning_and_bg_notify(path);
        test_eof_and_syntax_recovery(path);
    }
    free(path);
    printf("PASS: PTY interactive tests (%d round%s)\n", repeats, repeats == 1 ? "" : "s");
    return 0;
}
