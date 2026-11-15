/*
 * exec.c - AST execution engine: simple commands, pipelines, redirections,
 * subshells, logical operators (&&, ||), sequential/background lists,
 * and POSIX PATH lookup / exit status mapping (126, 127, 128+N).
 */
#include "exec.h"
#include "builtin.h"
#include "redir.h"
#include "signals.h"
#include <fcntl.h>
#include <sys/stat.h>

static void print_bg_started(const Job *job) {
    if (job && job->count > 0) {
        fprintf(stderr, "[%d] %ld\n", job->id, (long)job->procs[job->count - 1].pid);
    }
}

static char *resolve_command_path(const char *cmd, int *err_out) {
    if (strchr(cmd, '/')) {
        struct stat st;
        if (stat(cmd, &st) < 0) {
            *err_out = errno;
            return NULL;
        }
        if (S_ISDIR(st.st_mode)) {
            *err_out = EISDIR;
            return NULL;
        }
        return safe_strdup(cmd);
    }

    const char *path_env = getenv("PATH");
    if (!path_env || !*path_env) {
        *err_out = ENOENT;
        return NULL;
    }

    char *path_copy = safe_strdup(path_env);
    char *first_eacces = NULL;
    int saved_err = ENOENT;

    char *p = path_copy;
    while (p) {
        char *colon = strchr(p, ':');
        if (colon) *colon = '\0';

        const char *dir = (*p == '\0') ? "." : p;
        size_t dlen = strlen(dir);
        size_t clen = strlen(cmd);
        char *cand = safe_malloc(dlen + 1 + clen + 1);
        memcpy(cand, dir, dlen);
        cand[dlen] = '/';
        memcpy(cand + dlen + 1, cmd, clen + 1);

        struct stat st;
        if (stat(cand, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                if (!first_eacces) {
                    saved_err = EISDIR;
                }
                free(cand);
            } else if (access(cand, X_OK) == 0) {
                free(first_eacces);
                free(path_copy);
                return cand;
            } else {
                if (!first_eacces) {
                    first_eacces = cand;
                    saved_err = errno;
                } else {
                    free(cand);
                }
            }
        } else {
            free(cand);
        }

        p = colon ? colon + 1 : NULL;
    }

    free(path_copy);
    if (first_eacces) {
        *err_out = saved_err;
        free(first_eacces);
        return NULL;
    }
    *err_out = saved_err;
    return NULL;
}

static void exec_external(char **argv) {
    int err = 0;
    char *path = resolve_command_path(argv[0], &err);
    if (!path) {
        errno = err;
        if (err == ENOENT || err == ENOTDIR) {
            mysh_error(argv[0], "command not found");
            _exit(STATUS_NOT_FOUND);
        }
        mysh_syserror(argv[0]);
        _exit(STATUS_CANNOT_EXEC);
    }

    execv(path, argv);
    int exec_err = errno;
    free(path);
    errno = exec_err;
    mysh_syserror(argv[0]);
    if (exec_err == ENOENT) {
        _exit(STATUS_NOT_FOUND);
    }
    _exit(STATUS_CANNOT_EXEC);
}

static void setup_child_process(Shell *sh, pid_t pgid, bool background,
                                int in_fd, int out_fd) {
    pid_t target_pgid = pgid ? pgid : getpid();
    setpgid(0, target_pgid);
    if (sh->jobs.interactive && sh->jobs.tty_fd >= 0 && !background) {
        tcsetpgrp(sh->jobs.tty_fd, target_pgid);
    }

    if (signals_restore_child() < 0) {
        _exit(STATUS_ERROR);
    }

    if (in_fd != STDIN_FILENO) {
        if (dup2_eintr(in_fd, STDIN_FILENO) < 0) {
            mysh_syserror("dup2");
            _exit(STATUS_ERROR);
        }
        close_eintr(in_fd);
    } else if (!sh->jobs.interactive && background) {
        int nullfd = open("/dev/null", O_RDONLY);
        if (nullfd >= 0) {
            if (nullfd != STDIN_FILENO) {
                dup2_eintr(nullfd, STDIN_FILENO);
                close_eintr(nullfd);
            }
        }
    }
    if (out_fd != STDOUT_FILENO) {
        if (dup2_eintr(out_fd, STDOUT_FILENO) < 0) {
            mysh_syserror("dup2");
            _exit(STATUS_ERROR);
        }
        close_eintr(out_fd);
    }
}

static int exec_simple_builtin_direct(Shell *sh, const SimpleCmdNode *cmd) {
    SavedFd *saved = NULL;
    if (redir_save(cmd->redirs, &saved) < 0) {
        return STATUS_ERROR;
    }
    if (redir_apply(cmd->redirs) < 0) {
        redir_restore(saved);
        return STATUS_ERROR;
    }
    int st = builtin_run(sh, cmd->argc, cmd->argv);
    if (redir_restore(saved) < 0) {
        return STATUS_ERROR;
    }
    return st;
}

static pid_t spawn_stage(Shell *sh, const AstNode *node, pid_t pgid, bool background,
                         int in_fd, int out_fd, int extra_close_fd) {
    pid_t pid = fork();
    if (pid < 0) {
        mysh_syserror("fork");
        return -1;
    }

    if (pid == 0) {
        if (extra_close_fd >= 0) {
            close_eintr(extra_close_fd);
        }
        setup_child_process(sh, pgid, background, in_fd, out_fd);

        if (node->type == NODE_SIMPLE) {
            const SimpleCmdNode *cmd = &node->simple;
            if (redir_apply(cmd->redirs) < 0) {
                _exit(STATUS_ERROR);
            }
            if (builtin_is_known(cmd->argv[0])) {
                int st = builtin_run(sh, cmd->argc, cmd->argv);
                _exit(st);
            }
            exec_external(cmd->argv);
        } else if (node->type == NODE_SUBSHELL) {
            const SubshellNode *sub = &node->subshell;
            if (redir_apply(sub->redirs) < 0) {
                _exit(STATUS_ERROR);
            }
            sh->jobs.interactive = false;
            sh->jobs.tty_fd = -1;
            jobs_destroy(&sh->jobs, false);
            int st = execute(sh, sub->subshell_list);
            _exit(st);
        } else {
            /* e.g. NODE_AND_OR run in background */
            sh->jobs.interactive = false;
            sh->jobs.tty_fd = -1;
            jobs_destroy(&sh->jobs, false);
            int st = execute(sh, node);
            _exit(st);
        }
    }

    pid_t target_pgid = pgid ? pgid : pid;
    setpgid(pid, target_pgid);
    return pid;
}

static int exec_single_job_node(Shell *sh, const AstNode *node, bool background) {
    if (!background && node->type == NODE_SIMPLE && builtin_is_known(node->simple.argv[0])) {
        sh->status = exec_simple_builtin_direct(sh, &node->simple);
        return sh->status;
    }

    sh->exit_warned = false;
    char *label = ast_node_label(node);
    Job *job = jobs_add(&sh->jobs, label, background);
    free(label);

    pid_t pid = spawn_stage(sh, node, 0, background, STDIN_FILENO, STDOUT_FILENO, -1);
    if (pid < 0) {
        jobs_remove(&sh->jobs, job);
        sh->status = STATUS_ERROR;
        return sh->status;
    }

    jobs_add_process(job, pid);
    if (sh->jobs.interactive && sh->jobs.tty_fd >= 0 && !background) {
        tcsetpgrp(sh->jobs.tty_fd, job->pgid);
    }

    if (background) {
        print_bg_started(job);
        sh->status = STATUS_OK;
        return STATUS_OK;
    }

    sh->status = jobs_wait_fg(&sh->jobs, job);
    return sh->status;
}

static int exec_pipeline(Shell *sh, const PipelineNode *pipe_node,
                         const AstNode *full_node, bool background) {
    sh->exit_warned = false;
    char *label = ast_node_label(full_node);
    Job *job = jobs_add(&sh->jobs, label, background);
    free(label);

    int prev_read = STDIN_FILENO;
    pid_t pgid = 0;

    for (int i = 0; i < pipe_node->count; i++) {
        bool is_last = (i == pipe_node->count - 1);
        int pipefd[2] = {-1, -1};
        if (!is_last) {
            if (pipe(pipefd) < 0) {
                mysh_syserror("pipe");
                if (prev_read != STDIN_FILENO) close_eintr(prev_read);
                break;
            }
        }

        int out_fd = is_last ? STDOUT_FILENO : pipefd[1];
        int extra_close = is_last ? -1 : pipefd[0];
        pid_t pid = spawn_stage(sh, pipe_node->commands[i], pgid, background,
                                prev_read, out_fd, extra_close);

        if (prev_read != STDIN_FILENO) {
            close_eintr(prev_read);
        }
        if (!is_last) {
            close_eintr(pipefd[1]);
            prev_read = pipefd[0];
        } else {
            prev_read = STDIN_FILENO;
        }

        if (pid < 0) {
            if (!is_last) close_eintr(pipefd[0]);
            break;
        }
        if (pgid == 0) {
            pgid = pid;
        }
        jobs_add_process(job, pid);
    }

    if (job->count == 0) {
        jobs_remove(&sh->jobs, job);
        sh->status = STATUS_ERROR;
        return sh->status;
    }

    if (sh->jobs.interactive && sh->jobs.tty_fd >= 0 && !background) {
        tcsetpgrp(sh->jobs.tty_fd, job->pgid);
    }

    if (background) {
        print_bg_started(job);
        sh->status = STATUS_OK;
        return STATUS_OK;
    }

    sh->status = jobs_wait_fg(&sh->jobs, job);
    return sh->status;
}

static int exec_node_with_bg(Shell *sh, const AstNode *node, bool background) {
    if (!node) return STATUS_OK;

    switch (node->type) {
        case NODE_SIMPLE:
        case NODE_SUBSHELL:
            return exec_single_job_node(sh, node, background);

        case NODE_PIPELINE:
            return exec_pipeline(sh, &node->pipeline, node, background);

        case NODE_AND_OR:
            if (background) {
                return exec_single_job_node(sh, node, true);
            } else {
                int st = execute(sh, node->and_or.left);
                if (sh->exiting) return st;
                if ((node->and_or.type == AND_OR_AND && st == 0) ||
                    (node->and_or.type == AND_OR_OR && st != 0)) {
                    st = execute(sh, node->and_or.right);
                }
                sh->status = st;
                return st;
            }

        case NODE_LIST:
            for (int i = 0; i < node->list.count; i++) {
                exec_node_with_bg(sh, node->list.items[i].node,
                                  node->list.items[i].background);
                if (sh->exiting) break;
            }
            return sh->status;
    }
    return sh->status;
}

int execute(Shell *sh, const AstNode *node) {
    return exec_node_with_bg(sh, node, false);
}
