/*
 * jobs.c - POSIX job control: process groups, terminal ownership (tcsetpgrp),
 * waitpid(WUNTRACED/WCONTINUED/WNOHANG), notifications, and job specifiers.
 */
#include "jobs.h"
#include "signals.h"
#include <limits.h>
#include <signal.h>
#include <strings.h>
#include <sys/wait.h>

static void job_free(Job *job) {
    if (!job) return;
    free(job->label);
    free(job->procs);
    free(job);
}

int jobs_init(Jobs *j, bool interactive) {
    memset(j, 0, sizeof(*j));
    j->interactive = interactive;
    j->tty_fd = -1;

    if (!interactive) {
        j->shell_pgid = getpgrp();
        return 0;
    }

    if (isatty(STDIN_FILENO)) {
        j->tty_fd = STDIN_FILENO;
        while (tcgetpgrp(j->tty_fd) != (j->shell_pgid = getpgrp())) {
            kill(-j->shell_pgid, SIGTTIN);
        }
        pid_t pid = getpid();
        if (setpgid(pid, pid) < 0 && errno != EPERM) {
            mysh_syserror("setpgid");
            return -1;
        }
        j->shell_pgid = getpgrp();
        if (tcsetpgrp(j->tty_fd, j->shell_pgid) < 0 && errno != ENOTTY) {
            mysh_syserror("tcsetpgrp");
            return -1;
        }
        if (tcgetattr(j->tty_fd, &j->shell_modes) == 0) {
            j->has_shell_modes = true;
        }
    } else {
        j->shell_pgid = getpgrp();
    }
    return 0;
}

void jobs_destroy(Jobs *j, bool terminate) {
    if (terminate) {
        for (Job *cur = j->head; cur; cur = cur->next) {
            if (cur->pgid > 0 && job_get_state(cur) != JOB_DONE) {
                kill(-cur->pgid, SIGHUP);
                kill(-cur->pgid, SIGCONT);
            }
        }
        jobs_poll(j);
    }
    Job *cur = j->head;
    while (cur) {
        Job *next = cur->next;
        job_free(cur);
        cur = next;
    }
    j->head = NULL;
}

static int next_available_id(const Jobs *j) {
    int id = 1;
    while (true) {
        bool used = false;
        for (const Job *cur = j->head; cur; cur = cur->next) {
            if (cur->id == id) {
                used = true;
                break;
            }
        }
        if (!used) return id;
        id++;
    }
}

Job *jobs_add(Jobs *j, const char *label, bool background) {
    Job *job = safe_malloc(sizeof(Job));
    memset(job, 0, sizeof(*job));
    job->id = next_available_id(j);
    job->label = safe_strdup(label ? label : "");
    job->background = background;
    job->notified = background;
    job->order = ++j->clock;

    if (!j->head || j->head->id > job->id) {
        job->next = j->head;
        j->head = job;
    } else {
        Job *cur = j->head;
        while (cur->next && cur->next->id < job->id) {
            cur = cur->next;
        }
        job->next = cur->next;
        cur->next = job;
    }
    return job;
}

void jobs_add_process(Job *job, pid_t pid) {
    if (job->count == job->capacity) {
        job->capacity = job->capacity ? job->capacity * 2 : 4;
        job->procs = safe_realloc(job->procs, job->capacity * sizeof(JobProcess));
    }
    if (job->pgid == 0) {
        job->pgid = pid;
    }
    job->procs[job->count++] = (JobProcess){
        .pid = pid,
        .status = 0,
        .done = false,
        .stopped = false
    };
}

void jobs_remove(Jobs *j, Job *job) {
    if (!j || !job) return;
    Job **pp = &j->head;
    while (*pp) {
        if (*pp == job) {
            *pp = job->next;
            job_free(job);
            return;
        }
        pp = &(*pp)->next;
    }
}

JobState job_get_state(const Job *job) {
    bool all_done = true;
    bool any_stopped = false;
    for (size_t i = 0; i < job->count; i++) {
        if (!job->procs[i].done) {
            all_done = false;
            if (job->procs[i].stopped) {
                any_stopped = true;
            }
        }
    }
    if (all_done) return JOB_DONE;
    if (any_stopped) return JOB_STOPPED;
    return JOB_RUNNING;
}

int job_exit_status(const Job *job) {
    if (!job || job->count == 0) return 0;
    int st = job->procs[job->count - 1].status;
    if (WIFEXITED(st)) return WEXITSTATUS(st);
    if (WIFSIGNALED(st)) return 128 + WTERMSIG(st);
    if (WIFSTOPPED(st)) return 128 + WSTOPSIG(st);
    return 1;
}

bool jobs_has_stopped(const Jobs *j) {
    for (const Job *cur = j->head; cur; cur = cur->next) {
        if (job_get_state(cur) == JOB_STOPPED) return true;
    }
    return false;
}

static void record_process_status(Jobs *j, pid_t pid, int status) {
    for (Job *job = j->head; job; job = job->next) {
        for (size_t i = 0; i < job->count; i++) {
            if (job->procs[i].pid == pid) {
                JobState prev = job_get_state(job);
                if (WIFSTOPPED(status)) {
                    job->procs[i].stopped = true;
                    job->procs[i].status = status;
                    job->order = ++j->clock;
                } else if (WIFCONTINUED(status)) {
                    job->procs[i].stopped = false;
                } else {
                    job->procs[i].done = true;
                    job->procs[i].stopped = false;
                    job->procs[i].status = status;
                }
                if (job_get_state(job) != prev) {
                    job->notified = false;
                }
                return;
            }
        }
    }
}

void jobs_poll(Jobs *j) {
    signals_consume_chld();
    while (true) {
        int status = 0;
        pid_t pid = waitpid(-1, &status, WNOHANG | WUNTRACED | WCONTINUED);
        if (pid < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pid == 0) break;
        record_process_status(j, pid, status);
    }
}

static void find_markers(const Jobs *j, const Job **plus, const Job **minus) {
    *plus = NULL;
    *minus = NULL;
    for (const Job *cur = j->head; cur; cur = cur->next) {
        if (!*plus || cur->order > (*plus)->order) {
            *minus = *plus;
            *plus = cur;
        } else if (!*minus || cur->order > (*minus)->order) {
            *minus = cur;
        }
    }
}

static char job_marker(const Job *job, const Job *plus, const Job *minus) {
    if (job == plus) return '+';
    if (job == minus) return '-';
    return ' ';
}

static void print_job_line(const Job *job, char marker, const char *state_str, bool with_amp) {
    size_t len = strlen(job->label);
    bool ends_amp = (len >= 1 && job->label[len - 1] == '&');
    fprintf(stderr, "[%d]%c  %-24s%s%s\n",
            job->id, marker, state_str, job->label,
            (with_amp && !ends_amp) ? " &" : "");
}

void jobs_notify(Jobs *j) {
    jobs_poll(j);
    const Job *plus = NULL, *minus = NULL;
    find_markers(j, &plus, &minus);

    Job *cur = j->head;
    while (cur) {
        Job *next = cur->next;
        JobState st = job_get_state(cur);
        if (st == JOB_DONE) {
            if (!cur->notified) {
                print_job_line(cur, job_marker(cur, plus, minus), "Done", false);
            }
            jobs_remove(j, cur);
        } else if (st == JOB_STOPPED && !cur->notified) {
            print_job_line(cur, job_marker(cur, plus, minus), "Stopped", false);
            cur->notified = true;
        }
        cur = next;
    }
}

void jobs_print(Jobs *j) {
    jobs_poll(j);
    const Job *plus = NULL, *minus = NULL;
    find_markers(j, &plus, &minus);

    Job *cur = j->head;
    while (cur) {
        Job *next = cur->next;
        JobState st = job_get_state(cur);
        char marker = job_marker(cur, plus, minus);
        if (st == JOB_RUNNING) {
            printf("[%d]%c  %-24s%s\n", cur->id, marker, "Running", cur->label);
        } else if (st == JOB_STOPPED) {
            printf("[%d]%c  %-24s%s\n", cur->id, marker, "Stopped", cur->label);
        } else {
            printf("[%d]%c  %-24s%s\n", cur->id, marker, "Done", cur->label);
            jobs_remove(j, cur);
        }
        cur = next;
    }
}

Job *jobs_find(Jobs *j, const char *spec) {
    const Job *plus = NULL, *minus = NULL;
    find_markers(j, &plus, &minus);

    if (!spec || !*spec || strcmp(spec, "%+") == 0 || strcmp(spec, "%%") == 0 ||
        strcmp(spec, "%") == 0) {
        return (Job *)plus;
    }
    if (strcmp(spec, "%-") == 0) {
        return (Job *)minus;
    }
    if (spec[0] == '%' && isdigit((unsigned char)spec[1])) {
        char *end = NULL;
        long id = strtol(spec + 1, &end, 10);
        if (*end != '\0' || id <= 0 || id > INT_MAX) return NULL;
        for (Job *cur = j->head; cur; cur = cur->next) {
            if (cur->id == (int)id) return cur;
        }
        return NULL;
    }
    return NULL;
}

static void restore_shell_tty(Jobs *j) {
    if (j->interactive && j->tty_fd >= 0) {
        tcsetpgrp(j->tty_fd, j->shell_pgid);
        if (j->has_shell_modes) {
            tcsetattr(j->tty_fd, TCSADRAIN, &j->shell_modes);
        }
    }
}

int jobs_wait_fg(Jobs *j, Job *job) {
    if (!job) return 0;

    while (job_get_state(job) == JOB_RUNNING) {
        int status = 0;
        pid_t pid = waitpid(-job->pgid, &status, WUNTRACED);
        if (pid < 0) {
            if (errno == EINTR) continue;
            if (errno == ECHILD) break;
            mysh_syserror("waitpid");
            break;
        }
        record_process_status(j, pid, status);
    }

    JobState st = job_get_state(job);
    if (st == JOB_STOPPED) {
        jobs_poll(j);
        if (j->interactive && j->tty_fd >= 0) {
            if (tcgetattr(j->tty_fd, &job->modes) == 0) {
                job->has_modes = true;
            }
        }
        restore_shell_tty(j);
        job->background = false;
        job->notified = true;
        const Job *plus = NULL, *minus = NULL;
        find_markers(j, &plus, &minus);
        fputc('\n', stderr);
        print_job_line(job, job_marker(job, plus, minus), "Stopped", false);
        return job_exit_status(job);
    }

    restore_shell_tty(j);
    int exit_code = job_exit_status(job);
    jobs_remove(j, job);
    return exit_code;
}

int jobs_fg(Jobs *j, const char *spec) {
    if (!j->interactive) {
        mysh_error("fg", "no job control");
        return STATUS_ERROR;
    }
    jobs_poll(j);
    Job *job = jobs_find(j, spec);
    if (!job) {
        mysh_error("fg", "%s: no such job", spec ? spec : "current");
        return STATUS_ERROR;
    }

    printf("%s\n", job->label);
    fflush(stdout);

    for (size_t i = 0; i < job->count; i++) {
        if (!job->procs[i].done) {
            job->procs[i].stopped = false;
        }
    }
    job->background = false;
    job->notified = false;
    job->order = ++j->clock;

    if (j->tty_fd >= 0) {
        if (tcsetpgrp(j->tty_fd, job->pgid) < 0 && errno != ENOTTY) {
            mysh_syserror("tcsetpgrp");
        }
        if (job->has_modes) {
            tcsetattr(j->tty_fd, TCSADRAIN, &job->modes);
        }
    }
    if (kill(-job->pgid, SIGCONT) < 0) {
        mysh_syserror("fg");
        restore_shell_tty(j);
        return STATUS_ERROR;
    }
    return jobs_wait_fg(j, job);
}

int jobs_bg(Jobs *j, const char *spec) {
    if (!j->interactive) {
        mysh_error("bg", "no job control");
        return STATUS_ERROR;
    }
    jobs_poll(j);
    Job *job = jobs_find(j, spec);
    if (!job) {
        mysh_error("bg", "%s: no such job", spec ? spec : "current");
        return STATUS_ERROR;
    }

    for (size_t i = 0; i < job->count; i++) {
        if (!job->procs[i].done) {
            job->procs[i].stopped = false;
        }
    }
    job->background = true;
    job->notified = true;
    job->order = ++j->clock;

    const Job *plus = NULL, *minus = NULL;
    find_markers(j, &plus, &minus);
    print_job_line(job, job_marker(job, plus, minus), "Running", true);

    if (kill(-job->pgid, SIGCONT) < 0) {
        mysh_syserror("bg");
        return STATUS_ERROR;
    }
    return STATUS_OK;
}

static bool has_running_jobs(const Jobs *j) {
    for (const Job *cur = j->head; cur; cur = cur->next) {
        if (job_get_state(cur) == JOB_RUNNING) return true;
    }
    return false;
}

static Job *find_job_by_pid(Jobs *j, pid_t pid) {
    for (Job *cur = j->head; cur; cur = cur->next) {
        if (cur->pgid == pid) return cur;
        for (size_t i = 0; i < cur->count; i++) {
            if (cur->procs[i].pid == pid) return cur;
        }
    }
    return NULL;
}

int jobs_wait_builtin(Jobs *j, int argc, char **argv) {
    jobs_poll(j);

    if (argc == 1) {
        while (has_running_jobs(j)) {
            int status = 0;
            pid_t pid = waitpid(-1, &status, WUNTRACED);
            if (pid < 0) {
                if (errno == EINTR) continue;
                if (errno == ECHILD) break;
                mysh_syserror("wait");
                return STATUS_ERROR;
            }
            record_process_status(j, pid, status);
        }
        Job *cur = j->head;
        while (cur) {
            Job *next = cur->next;
            if (job_get_state(cur) == JOB_DONE) {
                jobs_remove(j, cur);
            }
            cur = next;
        }
        return STATUS_OK;
    }

    int last_status = STATUS_OK;
    for (int a = 1; a < argc; a++) {
        const char *arg = argv[a];
        Job *job = NULL;
        if (arg[0] == '%') {
            job = jobs_find(j, arg);
            if (!job) {
                mysh_error("wait", "%s: no such job", arg);
                last_status = STATUS_NOT_FOUND;
                continue;
            }
        } else {
            char *end = NULL;
            long val = strtol(arg, &end, 10);
            if (*arg == '\0' || *end != '\0' || val <= 0) {
                mysh_error("wait", "'%s': not a pid or valid job spec", arg);
                last_status = STATUS_SYNTAX_ERROR;
                continue;
            }
            job = find_job_by_pid(j, (pid_t)val);
            if (!job) {
                last_status = STATUS_NOT_FOUND;
                continue;
            }
        }

        while (job_get_state(job) == JOB_RUNNING) {
            int status = 0;
            pid_t pid = waitpid(-job->pgid, &status, WUNTRACED);
            if (pid < 0) {
                if (errno == EINTR) continue;
                if (errno == ECHILD) break;
                mysh_syserror("wait");
                return STATUS_ERROR;
            }
            record_process_status(j, pid, status);
        }
        last_status = job_exit_status(job);
        if (job_get_state(job) == JOB_DONE) {
            jobs_remove(j, job);
        }
    }
    return last_status;
}

static int parse_signal_spec(const char *s) {
    if (!s || !*s) return -1;
    if (isdigit((unsigned char)s[0])) {
        char *end = NULL;
        long n = strtol(s, &end, 10);
        if (*end != '\0' || n < 0 || n >= 64) return -1;
        return (int)n;
    }
    if (strncasecmp(s, "SIG", 3) == 0) {
        s += 3;
    }
    static const struct {
        const char *name;
        int sig;
    } table[] = {
        {"HUP", SIGHUP},   {"INT", SIGINT},   {"QUIT", SIGQUIT}, {"ILL", SIGILL},
        {"ABRT", SIGABRT}, {"FPE", SIGFPE},   {"KILL", SIGKILL}, {"SEGV", SIGSEGV},
        {"PIPE", SIGPIPE}, {"ALRM", SIGALRM}, {"TERM", SIGTERM}, {"USR1", SIGUSR1},
        {"USR2", SIGUSR2}, {"CHLD", SIGCHLD}, {"CONT", SIGCONT}, {"STOP", SIGSTOP},
        {"TSTP", SIGTSTP}, {"TTIN", SIGTTIN}, {"TTOU", SIGTTOU}, {NULL, 0}
    };
    for (size_t i = 0; table[i].name; i++) {
        if (strcasecmp(s, table[i].name) == 0) return table[i].sig;
    }
    return -1;
}

int jobs_kill_builtin(Jobs *j, int argc, char **argv) {
    int sig = SIGTERM;
    int i = 1;

    if (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            i++;
        } else if (strcmp(argv[i], "-s") == 0) {
            if (i + 1 >= argc) {
                mysh_error("kill", "-s requires a signal name or number");
                return STATUS_SYNTAX_ERROR;
            }
            sig = parse_signal_spec(argv[i + 1]);
            if (sig < 0) {
                mysh_error("kill", "%s: invalid signal specification", argv[i + 1]);
                return STATUS_ERROR;
            }
            i += 2;
        } else {
            sig = parse_signal_spec(argv[i] + 1);
            if (sig < 0) {
                mysh_error("kill", "%s: invalid signal specification", argv[i] + 1);
                return STATUS_ERROR;
            }
            i++;
        }
    }

    if (i >= argc) {
        mysh_error("kill", "usage: kill [-s SIGNAL | -SIGNAL] pid|%%job ...");
        return STATUS_SYNTAX_ERROR;
    }

    int rc = STATUS_OK;
    for (; i < argc; i++) {
        const char *target = argv[i];
        if (target[0] == '%') {
            Job *job = jobs_find(j, target);
            if (!job) {
                mysh_error("kill", "%s: no such job", target);
                rc = STATUS_ERROR;
                continue;
            }
            if (kill(-job->pgid, sig) < 0) {
                mysh_syserror("kill");
                rc = STATUS_ERROR;
                continue;
            }
            if ((sig == SIGTERM || sig == SIGHUP) && job_get_state(job) == JOB_STOPPED) {
                kill(-job->pgid, SIGCONT);
            }
        } else {
            char *end = NULL;
            long pid = strtol(target, &end, 10);
            if (*target == '\0' || *end != '\0') {
                mysh_error("kill", "%s: arguments must be process or job IDs", target);
                rc = STATUS_ERROR;
                continue;
            }
            if (kill((pid_t)pid, sig) < 0) {
                mysh_syserror("kill");
                rc = STATUS_ERROR;
            }
        }
    }

    jobs_poll(j);
    return rc;
}
