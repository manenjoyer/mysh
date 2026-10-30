#include "jobs.h"
#include <strings.h>

bool g_is_interactive = false;
pid_t g_shell_pgid = 0;
struct termios g_shell_tmodes;

static Job *g_job_list = NULL;
static int g_current_job_id = 0;
static int g_previous_job_id = 0;

void jobs_init(void) {
    g_job_list = NULL;
    g_current_job_id = 0;
    g_previous_job_id = 0;
}

static void update_current_previous_jobs(void) {
    if (!job_get_by_id(g_current_job_id)) {
        g_current_job_id = g_previous_job_id;
        g_previous_job_id = 0;
    }
    if (!job_get_by_id(g_previous_job_id)) {
        g_previous_job_id = 0;
    }

    if (g_current_job_id == 0 && g_job_list) {
        // Pick the latest added job
        Job *j = g_job_list;
        Job *latest = j;
        while (j) {
            if (j->id > latest->id) latest = j;
            j = j->next;
        }
        g_current_job_id = latest->id;
    }

    if (g_previous_job_id == 0 && g_job_list) {
        Job *j = g_job_list;
        Job *prev = NULL;
        while (j) {
            if (j->id != g_current_job_id) {
                if (!prev || j->id > prev->id) prev = j;
            }
            j = j->next;
        }
        if (prev) g_previous_job_id = prev->id;
    }
}

static int get_next_job_id(void) {
    int id = 1;
    while (1) {
        bool found = false;
        Job *j = g_job_list;
        while (j) {
            if (j->id == id) {
                found = true;
                break;
            }
            j = j->next;
        }
        if (!found) return id;
        id++;
    }
}

Job *job_create(pid_t pgid, const char *command) {
    Job *j = safe_malloc(sizeof(Job));
    j->id = 0;
    j->pgid = pgid;
    j->command = safe_strdup(command ? command : "");
    j->first_process = NULL;
    j->state = JOB_RUNNING;
    j->notified = false;
    j->next = NULL;
    return j;
}

void job_add_process(Job *job, pid_t pid) {
    Process *p = safe_malloc(sizeof(Process));
    p->pid = pid;
    p->completed = false;
    p->stopped = false;
    p->status = 0;
    p->next = NULL;

    if (!job->first_process) {
        job->first_process = p;
    } else {
        Process *curr = job->first_process;
        while (curr->next) curr = curr->next;
        curr->next = p;
    }
}

void job_add(Job *job) {
    job->id = get_next_job_id();
    job->next = g_job_list;
    g_job_list = job;

    if (job->id != g_current_job_id) {
        g_previous_job_id = g_current_job_id;
        g_current_job_id = job->id;
    }
}

Job *job_get_by_id(int id) {
    Job *j = g_job_list;
    while (j) {
        if (j->id == id) return j;
        j = j->next;
    }
    return NULL;
}

Job *job_get_by_pgid(pid_t pgid) {
    Job *j = g_job_list;
    while (j) {
        if (j->pgid == pgid) return j;
        j = j->next;
    }
    return NULL;
}

Job *job_get_by_pid(pid_t pid) {
    Job *j = g_job_list;
    while (j) {
        Process *p = j->first_process;
        while (p) {
            if (p->pid == pid) return j;
            p = p->next;
        }
        j = j->next;
    }
    return NULL;
}

Job *job_get_current(void) {
    return job_get_by_id(g_current_job_id);
}

Job *job_get_previous(void) {
    return job_get_by_id(g_previous_job_id);
}

Job *job_find_by_spec(const char *spec) {
    if (!spec || !*spec) return job_get_current();
    if (spec[0] == '%') {
        if (spec[1] == '\0' || strcmp(spec, "%+") == 0 || strcmp(spec, "%%") == 0) {
            return job_get_current();
        }
        if (strcmp(spec, "%-") == 0) {
            return job_get_previous();
        }
        char *endptr;
        long id = strtol(spec + 1, &endptr, 10);
        if (*endptr == '\0') {
            return job_get_by_id((int)id);
        }
        return NULL;
    }

    char *endptr;
    long pid = strtol(spec, &endptr, 10);
    if (*endptr == '\0') {
        Job *j = job_get_by_pid((pid_t)pid);
        if (j) return j;
        return job_get_by_pgid((pid_t)pid);
    }
    return NULL;
}

void job_free(Job *job) {
    if (!job) return;
    Process *p = job->first_process;
    while (p) {
        Process *next = p->next;
        free(p);
        p = next;
    }
    if (job->command) free(job->command);
    free(job);
}

void job_remove(Job *job) {
    if (!job) return;
    if (g_job_list == job) {
        g_job_list = job->next;
    } else {
        Job *curr = g_job_list;
        while (curr && curr->next != job) {
            curr = curr->next;
        }
        if (curr) curr->next = job->next;
    }
    update_current_previous_jobs();
    job_free(job);
}

static bool job_is_stopped(Job *job) {
    Process *p = job->first_process;
    while (p) {
        if (!p->completed && !p->stopped) return false;
        p = p->next;
    }
    return true;
}

static bool job_is_completed(Job *job) {
    Process *p = job->first_process;
    while (p) {
        if (!p->completed) return false;
        p = p->next;
    }
    return true;
}

void jobs_update_status(void) {
    int status;
    pid_t pid;

    while (1) {
        pid = waitpid(-1, &status, WNOHANG | WUNTRACED | WCONTINUED);
        if (pid <= 0) break;

        Job *j = job_get_by_pid(pid);
        if (!j) continue;

        Process *p = j->first_process;
        while (p) {
            if (p->pid == pid) {
                p->status = status;
                if (WIFSTOPPED(status)) {
                    p->stopped = true;
                } else if (WIFCONTINUED(status)) {
                    p->stopped = false;
                } else {
                    p->completed = true;
                }
                break;
            }
            p = p->next;
        }

        if (job_is_completed(j)) {
            j->state = JOB_DONE;
        } else if (job_is_stopped(j)) {
            j->state = JOB_STOPPED;
        } else {
            j->state = JOB_RUNNING;
        }
    }
}

void jobs_notify_and_cleanup(void) {
    jobs_update_status();

    Job *curr = g_job_list;
    Job *prev = NULL;

    while (curr) {
        Job *next = curr->next;
        char marker = ' ';
        if (curr->id == g_current_job_id) marker = '+';
        else if (curr->id == g_previous_job_id) marker = '-';

        if (curr->state == JOB_DONE) {
            printf("[%d]%c  %-24s%s\n", curr->id, marker, "Done", curr->command);
            if (prev) {
                prev->next = next;
            } else {
                g_job_list = next;
            }
            job_free(curr);
            update_current_previous_jobs();
            curr = next;
            continue;
        } else if (curr->state == JOB_STOPPED && !curr->notified) {
            printf("[%d]%c  %-24s%s\n", curr->id, marker, "Stopped", curr->command);
            curr->notified = true;
        }

        prev = curr;
        curr = next;
    }
}

int jobs_has_stopped(void) {
    jobs_update_status();
    Job *j = g_job_list;
    while (j) {
        if (j->state == JOB_STOPPED) return 1;
        j = j->next;
    }
    return 0;
}

int job_wait_foreground(Job *job) {
    int status = 0;
    int last_status = 0;

    if (g_is_interactive) {
        tcsetpgrp(STDIN_FILENO, job->pgid);
    }

    while (!job_is_completed(job) && !job_is_stopped(job)) {
        pid_t pid = waitpid(-job->pgid, &status, WUNTRACED);
        if (pid < 0) {
            if (errno == EINTR) continue;
            break;
        }

        Process *p = job->first_process;
        while (p) {
            if (p->pid == pid) {
                p->status = status;
                last_status = status;
                if (WIFSTOPPED(status)) {
                    p->stopped = true;
                } else {
                    p->completed = true;
                }
                break;
            }
            p = p->next;
        }
    }

    if (g_is_interactive) {
        tcsetpgrp(STDIN_FILENO, g_shell_pgid);
        tcgetattr(STDIN_FILENO, &g_shell_tmodes);
    }

    if (job_is_stopped(job)) {
        job->state = JOB_STOPPED;
        job->notified = true;
        if (job->id != g_current_job_id) {
            g_previous_job_id = g_current_job_id;
            g_current_job_id = job->id;
        }
        int sig = WSTOPSIG(last_status);
        printf("\n[%d]+  Stopped                 %s\n", job->id, job->command);
        return 128 + sig;
    }

    int exit_code = 0;
    if (WIFEXITED(last_status)) {
        exit_code = WEXITSTATUS(last_status);
    } else if (WIFSIGNALED(last_status)) {
        exit_code = 128 + WTERMSIG(last_status);
        if (WTERMSIG(last_status) != SIGINT) {
            printf("\n");
        }
    }

    job_remove(job);
    return exit_code;
}

void job_put_in_foreground(Job *job, bool cont) {
    job->state = JOB_RUNNING;
    if (cont) {
        kill(-job->pgid, SIGCONT);
    }
    job_wait_foreground(job);
}

void job_put_in_background(Job *job, bool cont) {
    job->state = JOB_RUNNING;
    job->notified = false;
    if (cont) {
        kill(-job->pgid, SIGCONT);
    }
    if (job->id != g_current_job_id) {
        g_previous_job_id = g_current_job_id;
        g_current_job_id = job->id;
    }
}

int builtin_jobs(int argc, char **argv) {
    (void)argc;
    (void)argv;
    jobs_update_status();

    Job *j = g_job_list;
    while (j) {
        char marker = ' ';
        if (j->id == g_current_job_id) marker = '+';
        else if (j->id == g_previous_job_id) marker = '-';

        const char *state_str = "Running";
        if (j->state == JOB_STOPPED) state_str = "Stopped";
        else if (j->state == JOB_DONE) state_str = "Done";

        printf("[%d]%c  %-24s%s\n", j->id, marker, state_str, j->command);
        j = j->next;
    }
    return 0;
}

int builtin_fg(int argc, char **argv) {
    if (!g_is_interactive) {
        mysh_error("fg", "no job control");
        return 1;
    }

    const char *spec = (argc > 1) ? argv[1] : NULL;
    Job *j = job_find_by_spec(spec);
    if (!j) {
        mysh_error("fg", "%s: no such job", spec ? spec : "current");
        return 1;
    }

    printf("%s\n", j->command);
    job_put_in_foreground(j, true);
    return 0;
}

int builtin_bg(int argc, char **argv) {
    if (!g_is_interactive) {
        mysh_error("bg", "no job control");
        return 1;
    }

    const char *spec = (argc > 1) ? argv[1] : NULL;
    Job *j = job_find_by_spec(spec);
    if (!j) {
        mysh_error("bg", "%s: no such job", spec ? spec : "current");
        return 1;
    }

    job_put_in_background(j, true);
    return 0;
}

int builtin_wait(int argc, char **argv) {
    if (argc == 1) {
        // Wait for all background jobs
        while (1) {
            jobs_update_status();
            bool running = false;
            Job *j = g_job_list;
            while (j) {
                if (j->state == JOB_RUNNING) {
                    running = true;
                    break;
                }
                j = j->next;
            }
            if (!running) break;

            int status;
            pid_t p = waitpid(-1, &status, 0);
            if (p < 0) {
                if (errno == EINTR) continue;
                break;
            }
        }
        jobs_notify_and_cleanup();
        return 0;
    }

    // Wait for specified pid or %n
    Job *j = job_find_by_spec(argv[1]);
    if (!j) {
        // Check if it's an external pid
        char *endptr;
        long pid = strtol(argv[1], &endptr, 10);
        if (*endptr == '\0') {
            int status = 0;
            while (1) {
                pid_t res = waitpid((pid_t)pid, &status, 0);
                if (res < 0) {
                    if (errno == EINTR) continue;
                    mysh_error("wait", "pid %ld is not a child of this shell", pid);
                    return 127;
                }
                if (WIFEXITED(status)) return WEXITSTATUS(status);
                if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
                return 0;
            }
        }
        mysh_error("wait", "%s: no such job or pid", argv[1]);
        return 127;
    }

    if (g_is_interactive) {
        while (!job_is_completed(j) && !job_is_stopped(j)) {
            int status;
            pid_t p = waitpid(-j->pgid, &status, WUNTRACED);
            if (p < 0) {
                if (errno == EINTR) continue;
                break;
            }
            Process *proc = j->first_process;
            while (proc) {
                if (proc->pid == p) {
                    proc->status = status;
                    if (WIFSTOPPED(status)) proc->stopped = true;
                    else proc->completed = true;
                    break;
                }
                proc = proc->next;
            }
        }
    } else {
        Process *proc = j->first_process;
        while (proc) {
            int status = 0;
            while (waitpid(proc->pid, &status, 0) < 0) {
                if (errno == EINTR) continue;
                break;
            }
            proc->status = status;
            proc->completed = true;
            proc = proc->next;
        }
    }

    int exit_code = 0;
    Process *last = j->first_process;
    while (last && last->next) last = last->next;
    if (last) {
        if (WIFEXITED(last->status)) exit_code = WEXITSTATUS(last->status);
        else if (WIFSIGNALED(last->status)) exit_code = 128 + WTERMSIG(last->status);
    }
    if (job_is_completed(j)) {
        job_remove(j);
    }
    return exit_code;
}

static int parse_signal_name(const char *name) {
    if (strcasecmp(name, "HUP") == 0 || strcasecmp(name, "SIGHUP") == 0) return SIGHUP;
    if (strcasecmp(name, "INT") == 0 || strcasecmp(name, "SIGINT") == 0) return SIGINT;
    if (strcasecmp(name, "QUIT") == 0 || strcasecmp(name, "SIGQUIT") == 0) return SIGQUIT;
    if (strcasecmp(name, "KILL") == 0 || strcasecmp(name, "SIGKILL") == 0) return SIGKILL;
    if (strcasecmp(name, "TERM") == 0 || strcasecmp(name, "SIGTERM") == 0) return SIGTERM;
    if (strcasecmp(name, "STOP") == 0 || strcasecmp(name, "SIGSTOP") == 0) return SIGSTOP;
    if (strcasecmp(name, "TSTP") == 0 || strcasecmp(name, "SIGTSTP") == 0) return SIGTSTP;
    if (strcasecmp(name, "CONT") == 0 || strcasecmp(name, "SIGCONT") == 0) return SIGCONT;
    if (strcasecmp(name, "USR1") == 0 || strcasecmp(name, "SIGUSR1") == 0) return SIGUSR1;
    if (strcasecmp(name, "USR2") == 0 || strcasecmp(name, "SIGUSR2") == 0) return SIGUSR2;

    char *endptr;
    long num = strtol(name, &endptr, 10);
    if (*endptr == '\0' && num > 0 && num < 64) {
        return (int)num;
    }
    return -1;
}

int builtin_kill(int argc, char **argv) {
    if (argc < 2) {
        mysh_error("kill", "usage: kill [-s SIGNAL | -SIGNAL] target ...");
        return 1;
    }

    int sig = SIGTERM;
    int arg_idx = 1;

    if (strcmp(argv[arg_idx], "-s") == 0) {
        if (arg_idx + 1 >= argc) {
            mysh_error("kill", "-s requires an argument");
            return 1;
        }
        sig = parse_signal_name(argv[arg_idx + 1]);
        if (sig < 0) {
            mysh_error("kill", "%s: invalid signal specification", argv[arg_idx + 1]);
            return 1;
        }
        arg_idx += 2;
    } else if (argv[arg_idx][0] == '-' && argv[arg_idx][1] != '\0' && !isdigit((unsigned char)argv[arg_idx][1])) {
        sig = parse_signal_name(argv[arg_idx] + 1);
        if (sig < 0) {
            mysh_error("kill", "%s: invalid signal specification", argv[arg_idx]);
            return 1;
        }
        arg_idx++;
    } else if (argv[arg_idx][0] == '-' && isdigit((unsigned char)argv[arg_idx][1])) {
        // Can be -9
        sig = parse_signal_name(argv[arg_idx] + 1);
        if (sig < 0) {
            mysh_error("kill", "%s: invalid signal specification", argv[arg_idx]);
            return 1;
        }
        arg_idx++;
    }

    if (arg_idx >= argc) {
        mysh_error("kill", "usage: kill [-s SIGNAL | -SIGNAL] target ...");
        return 1;
    }

    int ret = 0;
    for (int i = arg_idx; i < argc; i++) {
        const char *target = argv[i];
        if (target[0] == '%') {
            Job *j = job_find_by_spec(target);
            if (!j) {
                mysh_error("kill", "%s: no such job", target);
                ret = 1;
                continue;
            }
            int kill_res = -1;
            if (g_is_interactive && j->pgid > 0) {
                kill_res = kill(-j->pgid, sig);
            }
            if (kill_res < 0) {
                Process *p = j->first_process;
                while (p) {
                    if (kill(p->pid, sig) == 0) {
                        kill_res = 0;
                    }
                    p = p->next;
                }
            }
            if (kill_res < 0) {
                mysh_error_system("kill", target);
                ret = 1;
            }
        } else {
            char *endptr;
            long pid = strtol(target, &endptr, 10);
            if (*endptr != '\0') {
                mysh_error("kill", "%s: arguments must be process or job IDs", target);
                ret = 1;
                continue;
            }
            if (kill((pid_t)pid, sig) < 0) {
                mysh_error_system("kill", target);
                ret = 1;
            }
        }
    }

    return ret;
}
