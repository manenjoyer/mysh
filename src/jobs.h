#ifndef JOBS_H
#define JOBS_H

#include "common.h"

typedef enum {
    JOB_RUNNING,
    JOB_STOPPED,
    JOB_DONE
} JobState;

typedef struct Process {
    pid_t pid;
    bool completed;
    bool stopped;
    int status;
    struct Process *next;
} Process;

typedef struct Job {
    int id;
    pid_t pgid;
    char *command;
    Process *first_process;
    JobState state;
    bool notified;
    struct Job *next;
} Job;

extern bool g_is_interactive;
extern pid_t g_shell_pgid;
extern struct termios g_shell_tmodes;

void jobs_init(void);
Job *job_create(pid_t pgid, const char *command);
void job_add_process(Job *job, pid_t pid);
void job_add(Job *job);
Job *job_get_by_id(int id);
Job *job_get_by_pgid(pid_t pgid);
Job *job_get_by_pid(pid_t pid);
Job *job_get_current(void);
Job *job_get_previous(void);
Job *job_find_by_spec(const char *spec);

void job_free(Job *job);
void job_remove(Job *job);

int job_wait_foreground(Job *job);
void job_put_in_foreground(Job *job, bool cont);
void job_put_in_background(Job *job, bool cont);

void jobs_update_status(void);
void jobs_notify_and_cleanup(void);
int jobs_has_stopped(void);

int builtin_jobs(int argc, char **argv);
int builtin_fg(int argc, char **argv);
int builtin_bg(int argc, char **argv);
int builtin_wait(int argc, char **argv);
int builtin_kill(int argc, char **argv);

#endif /* JOBS_H */
