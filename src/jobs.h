/*
 * jobs.h - Job table, process group management, terminal control, and
 * job-control built-in helpers (jobs, fg, bg, wait, kill).
 */
#ifndef JOBS_H
#define JOBS_H

#include "common.h"
#include <sys/types.h>
#include <termios.h>

typedef enum {
    JOB_RUNNING,
    JOB_STOPPED,
    JOB_DONE
} JobState;

typedef struct {
    pid_t pid;
    int status;
    bool done;
    bool stopped;
} JobProcess;

typedef struct Job {
    int id;
    pid_t pgid;
    char *label;
    JobProcess *procs;
    size_t count;
    size_t capacity;
    bool background;
    bool notified;
    unsigned long order;
    struct termios modes;
    bool has_modes;
    struct Job *next;
} Job;

typedef struct {
    Job *head;
    unsigned long clock;
    bool interactive;
    int tty_fd;
    pid_t shell_pgid;
    struct termios shell_modes;
    bool has_shell_modes;
} Jobs;

int jobs_init(Jobs *j, bool interactive);
void jobs_destroy(Jobs *j, bool terminate);

Job *jobs_add(Jobs *j, const char *label, bool background);
void jobs_add_process(Job *job, pid_t pid);
void jobs_remove(Jobs *j, Job *job);

void jobs_poll(Jobs *j);
void jobs_notify(Jobs *j);
void jobs_print(Jobs *j);

JobState job_get_state(const Job *job);
int job_exit_status(const Job *job);
bool jobs_has_stopped(const Jobs *j);

Job *jobs_find(Jobs *j, const char *spec);
int jobs_wait_fg(Jobs *j, Job *job);
int jobs_fg(Jobs *j, const char *spec);
int jobs_bg(Jobs *j, const char *spec);
int jobs_wait_builtin(Jobs *j, int argc, char **argv);
int jobs_kill_builtin(Jobs *j, int argc, char **argv);

#endif /* JOBS_H */
