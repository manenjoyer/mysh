#include "exec.h"
#include "builtin.h"
#include "jobs.h"
#include "redir.h"
#include "signals.h"

static int exec_pipeline(PipelineNode *pipeline, bool background, const char *cmd_str);
static int exec_subshell(SubshellNode *subshell, bool background, const char *cmd_str);
static int exec_simple(SimpleCmdNode *simple, bool background, const char *cmd_str);
static int exec_and_or(AndOrNode *and_or);

char *ast_to_cmd_string(const AstNode *node) {
    if (!node) return safe_strdup("");

    char buf[1024];
    buf[0] = '\0';

    switch (node->type) {
        case NODE_SIMPLE: {
            size_t pos = 0;
            for (int i = 0; i < node->simple.argc; i++) {
                pos += snprintf(buf + pos, sizeof(buf) - pos, "%s%s",
                                node->simple.argv[i], (i + 1 < node->simple.argc) ? " " : "");
            }
            Redirection *r = node->simple.redirs;
            while (r && pos < sizeof(buf) - 32) {
                const char *op = (r->type == REDIR_INPUT) ? "<" : (r->type == REDIR_OUTPUT ? ">" : ">>");
                pos += snprintf(buf + pos, sizeof(buf) - pos, " %s %s", op, r->filename ? r->filename : "");
                r = r->next;
            }
            return safe_strdup(buf);
        }

        case NODE_PIPELINE: {
            size_t pos = 0;
            for (int i = 0; i < node->pipeline.count; i++) {
                char *s = ast_to_cmd_string(node->pipeline.commands[i]);
                pos += snprintf(buf + pos, sizeof(buf) - pos, "%s%s", s,
                                (i + 1 < node->pipeline.count) ? " | " : "");
                free(s);
            }
            return safe_strdup(buf);
        }

        case NODE_SUBSHELL: {
            char *inner = ast_to_cmd_string(node->subshell.subshell_list);
            size_t pos = snprintf(buf, sizeof(buf), "( %s )", inner);
            free(inner);
            Redirection *r = node->subshell.redirs;
            while (r && pos < sizeof(buf) - 32) {
                const char *op = (r->type == REDIR_INPUT) ? "<" : (r->type == REDIR_OUTPUT ? ">" : ">>");
                pos += snprintf(buf + pos, sizeof(buf) - pos, " %s %s", op, r->filename ? r->filename : "");
                r = r->next;
            }
            return safe_strdup(buf);
        }

        case NODE_AND_OR: {
            char *l = ast_to_cmd_string(node->and_or.left);
            char *r = ast_to_cmd_string(node->and_or.right);
            snprintf(buf, sizeof(buf), "%s %s %s", l,
                     (node->and_or.type == AND_OR_AND) ? "&&" : "||", r);
            free(l);
            free(r);
            return safe_strdup(buf);
        }

        case NODE_LIST: {
            size_t pos = 0;
            for (int i = 0; i < node->list.count; i++) {
                char *s = ast_to_cmd_string(node->list.items[i].node);
                pos += snprintf(buf + pos, sizeof(buf) - pos, "%s%s ", s,
                                node->list.items[i].background ? " &" : ";");
                free(s);
            }
            return safe_strdup(buf);
        }
    }

    return safe_strdup("");
}

static void exec_command_in_child(AstNode *cmd, Redirection *extra_redirs) {
    if (cmd->type == NODE_SIMPLE) {
        SimpleCmdNode *simple = &cmd->simple;
        if (extra_redirs) {
            if (redir_apply(extra_redirs, NULL, NULL) != 0) {
                exit(1);
            }
        }
        if (simple->redirs) {
            if (redir_apply(simple->redirs, NULL, NULL) != 0) {
                exit(1);
            }
        }
        if (builtin_is_builtin(simple->argv[0])) {
            int ret = builtin_execute(simple->argc, simple->argv, NULL);
            exit(ret);
        }
        signals_restore_defaults();
        execvp(simple->argv[0], simple->argv);
        int err = errno;
        mysh_error_system(simple->argv[0], NULL);
        if (err == ENOENT) {
            exit(STATUS_CMD_NOT_FOUND);
        } else {
            exit(STATUS_CANNOT_EXEC);
        }
    } else if (cmd->type == NODE_SUBSHELL) {
        if (extra_redirs) {
            if (redir_apply(extra_redirs, NULL, NULL) != 0) {
                exit(1);
            }
        }
        if (cmd->subshell.redirs) {
            if (redir_apply(cmd->subshell.redirs, NULL, NULL) != 0) {
                exit(1);
            }
        }
        signals_restore_defaults();
        int ret = exec_node(cmd->subshell.subshell_list);
        exit(ret);
    }
    exit(1);
}

static int exec_simple(SimpleCmdNode *simple, bool background, const char *cmd_str) {
    if (!simple || simple->argc == 0) return 0;

    // Standalone builtins without background execution run directly in the shell process
    if (!background && builtin_is_builtin(simple->argv[0])) {
        return builtin_execute(simple->argc, simple->argv, simple->redirs);
    }

    if (g_is_interactive) {
        Job *job = job_create(0, cmd_str);
        job_add(job);

        pid_t pid = fork();
        if (pid < 0) {
            mysh_error_system("fork", NULL);
            job_remove(job);
            return 1;
        }

        if (pid == 0) {
            pid_t child_pid = getpid();
            setpgid(child_pid, child_pid);

            if (!background) {
                tcsetpgrp(STDIN_FILENO, child_pid);
            }

            if (simple->redirs) {
                if (redir_apply(simple->redirs, NULL, NULL) != 0) {
                    exit(1);
                }
            }

            if (builtin_is_builtin(simple->argv[0])) {
                int ret = builtin_execute(simple->argc, simple->argv, NULL);
                exit(ret);
            }

            signals_restore_defaults();
            execvp(simple->argv[0], simple->argv);
            int err = errno;
            mysh_error_system(simple->argv[0], NULL);
            if (err == ENOENT) {
                exit(STATUS_CMD_NOT_FOUND);
            } else {
                exit(STATUS_CANNOT_EXEC);
            }
        }

        job->pgid = pid;
        setpgid(pid, pid);
        job_add_process(job, pid);

        if (background) {
            printf("[%d] %d\n", job->id, (int)pid);
            fflush(stdout);
            job_put_in_background(job, false);
            return 0;
        } else {
            return job_wait_foreground(job);
        }
    } else {
        // Non-interactive mode (job control disabled)
        pid_t pid = fork();
        if (pid < 0) {
            mysh_error_system("fork", NULL);
            return 1;
        }

        if (pid == 0) {
            if (simple->redirs) {
                if (redir_apply(simple->redirs, NULL, NULL) != 0) {
                    exit(1);
                }
            }

            if (builtin_is_builtin(simple->argv[0])) {
                int ret = builtin_execute(simple->argc, simple->argv, NULL);
                exit(ret);
            }

            signals_restore_defaults();
            execvp(simple->argv[0], simple->argv);
            int err = errno;
            mysh_error_system(simple->argv[0], NULL);
            if (err == ENOENT) {
                exit(STATUS_CMD_NOT_FOUND);
            } else {
                exit(STATUS_CANNOT_EXEC);
            }
        }

        if (background) {
            Job *job = job_create(pid, cmd_str);
            job_add(job);
            job_add_process(job, pid);
            return 0;
        } else {
            int status = 0;
            while (waitpid(pid, &status, 0) < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (WIFEXITED(status)) return WEXITSTATUS(status);
            if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
            return 0;
        }
    }
}

static int exec_subshell(SubshellNode *subshell, bool background, const char *cmd_str) {
    if (g_is_interactive) {
        Job *job = job_create(0, cmd_str);
        job_add(job);

        pid_t pid = fork();
        if (pid < 0) {
            mysh_error_system("fork", NULL);
            job_remove(job);
            return 1;
        }

        if (pid == 0) {
            pid_t child_pid = getpid();
            setpgid(child_pid, child_pid);

            if (!background) {
                tcsetpgrp(STDIN_FILENO, child_pid);
            }

            if (subshell->redirs) {
                if (redir_apply(subshell->redirs, NULL, NULL) != 0) {
                    exit(1);
                }
            }

            signals_restore_defaults();
            int ret = exec_node(subshell->subshell_list);
            exit(ret);
        }

        job->pgid = pid;
        setpgid(pid, pid);
        job_add_process(job, pid);

        if (background) {
            printf("[%d] %d\n", job->id, (int)pid);
            fflush(stdout);
            job_put_in_background(job, false);
            return 0;
        } else {
            return job_wait_foreground(job);
        }
    } else {
        pid_t pid = fork();
        if (pid < 0) {
            mysh_error_system("fork", NULL);
            return 1;
        }

        if (pid == 0) {
            if (subshell->redirs) {
                if (redir_apply(subshell->redirs, NULL, NULL) != 0) {
                    exit(1);
                }
            }
            signals_restore_defaults();
            int ret = exec_node(subshell->subshell_list);
            exit(ret);
        }

        if (background) {
            Job *job = job_create(pid, cmd_str);
            job_add(job);
            job_add_process(job, pid);
            return 0;
        } else {
            int status = 0;
            while (waitpid(pid, &status, 0) < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (WIFEXITED(status)) return WEXITSTATUS(status);
            if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
            return 0;
        }
    }
}

static int exec_pipeline(PipelineNode *pipeline, bool background, const char *cmd_str) {
    int n = pipeline->count;
    if (n == 1) {
        AstNode *cmd = pipeline->commands[0];
        if (cmd->type == NODE_SIMPLE) {
            return exec_simple(&cmd->simple, background, cmd_str);
        } else if (cmd->type == NODE_SUBSHELL) {
            return exec_subshell(&cmd->subshell, background, cmd_str);
        }
    }

    int pipefds[2 * (n - 1)];
    for (int i = 0; i < n - 1; i++) {
        if (pipe(pipefds + i * 2) < 0) {
            mysh_error_system("pipe", NULL);
            return 1;
        }
    }

    if (g_is_interactive) {
        Job *job = job_create(0, cmd_str);
        job_add(job);
        pid_t first_pid = 0;

        for (int i = 0; i < n; i++) {
            pid_t pid = fork();
            if (pid < 0) {
                mysh_error_system("fork", NULL);
                for (int k = 0; k < 2 * (n - 1); k++) close(pipefds[k]);
                job_remove(job);
                return 1;
            }

            if (pid == 0) {
                pid_t my_pid = getpid();
                if (i == 0) {
                    setpgid(my_pid, my_pid);
                } else {
                    setpgid(my_pid, first_pid);
                }

                if (!background) {
                    tcsetpgrp(STDIN_FILENO, (i == 0) ? my_pid : first_pid);
                }

                if (i > 0) {
                    if (dup2(pipefds[(i - 1) * 2], STDIN_FILENO) < 0) exit(1);
                }

                if (i < n - 1) {
                    if (dup2(pipefds[i * 2 + 1], STDOUT_FILENO) < 0) exit(1);
                }

                for (int k = 0; k < 2 * (n - 1); k++) close(pipefds[k]);

                exec_command_in_child(pipeline->commands[i], NULL);
                exit(1);
            }

            if (i == 0) {
                first_pid = pid;
                job->pgid = pid;
                setpgid(pid, pid);
            } else {
                setpgid(pid, first_pid);
            }
            job_add_process(job, pid);
        }

        for (int k = 0; k < 2 * (n - 1); k++) close(pipefds[k]);

        if (background) {
            printf("[%d] %d\n", job->id, (int)first_pid);
            fflush(stdout);
            job_put_in_background(job, false);
            return 0;
        } else {
            return job_wait_foreground(job);
        }
    } else {
        pid_t pids[n];
        for (int i = 0; i < n; i++) {
            pid_t pid = fork();
            if (pid < 0) {
                mysh_error_system("fork", NULL);
                for (int k = 0; k < 2 * (n - 1); k++) close(pipefds[k]);
                return 1;
            }

            if (pid == 0) {
                if (i > 0) {
                    if (dup2(pipefds[(i - 1) * 2], STDIN_FILENO) < 0) exit(1);
                }

                if (i < n - 1) {
                    if (dup2(pipefds[i * 2 + 1], STDOUT_FILENO) < 0) exit(1);
                }

                for (int k = 0; k < 2 * (n - 1); k++) close(pipefds[k]);

                exec_command_in_child(pipeline->commands[i], NULL);
                exit(1);
            }

            pids[i] = pid;
        }

        for (int k = 0; k < 2 * (n - 1); k++) close(pipefds[k]);

        if (background) {
            Job *job = job_create(pids[0], cmd_str);
            job_add(job);
            for (int i = 0; i < n; i++) {
                job_add_process(job, pids[i]);
            }
            return 0;
        } else {
            int last_status = 0;
            for (int i = 0; i < n; i++) {
                int status = 0;
                while (waitpid(pids[i], &status, 0) < 0) {
                    if (errno == EINTR) continue;
                    break;
                }
                if (i == n - 1) last_status = status;
            }
            if (WIFEXITED(last_status)) return WEXITSTATUS(last_status);
            if (WIFSIGNALED(last_status)) return 128 + WTERMSIG(last_status);
            return 0;
        }
    }
}

static int exec_and_or(AndOrNode *and_or) {
    char *l_str = ast_to_cmd_string(and_or->left);
    int status = 0;

    if (and_or->left->type == NODE_PIPELINE) {
        status = exec_pipeline(&and_or->left->pipeline, false, l_str);
    } else if (and_or->left->type == NODE_SIMPLE) {
        status = exec_simple(&and_or->left->simple, false, l_str);
    } else if (and_or->left->type == NODE_SUBSHELL) {
        status = exec_subshell(&and_or->left->subshell, false, l_str);
    } else {
        status = exec_node(and_or->left);
    }
    free(l_str);

    g_last_status = status;

    if (and_or->type == AND_OR_AND) {
        if (status == 0) {
            return exec_node(and_or->right);
        }
    } else if (and_or->type == AND_OR_OR) {
        if (status != 0) {
            return exec_node(and_or->right);
        }
    }

    return status;
}

int exec_list(ListNode *list) {
    int status = 0;

    for (int i = 0; i < list->count; i++) {
        AstNode *item = list->items[i].node;
        bool background = list->items[i].background;
        char *cmd_str = ast_to_cmd_string(item);

        if (item->type == NODE_SIMPLE) {
            status = exec_simple(&item->simple, background, cmd_str);
        } else if (item->type == NODE_SUBSHELL) {
            status = exec_subshell(&item->subshell, background, cmd_str);
        } else if (item->type == NODE_PIPELINE) {
            status = exec_pipeline(&item->pipeline, background, cmd_str);
        } else if (item->type == NODE_AND_OR) {
            status = exec_and_or(&item->and_or);
        } else if (item->type == NODE_LIST) {
            status = exec_list(&item->list);
        }

        free(cmd_str);
        if (!background) {
            g_last_status = status;
        }
    }

    return status;
}

int exec_node(AstNode *node) {
    if (!node) return 0;

    switch (node->type) {
        case NODE_SIMPLE: {
            char *s = ast_to_cmd_string(node);
            int ret = exec_simple(&node->simple, false, s);
            free(s);
            g_last_status = ret;
            return ret;
        }
        case NODE_SUBSHELL: {
            char *s = ast_to_cmd_string(node);
            int ret = exec_subshell(&node->subshell, false, s);
            free(s);
            g_last_status = ret;
            return ret;
        }
        case NODE_PIPELINE: {
            char *s = ast_to_cmd_string(node);
            int ret = exec_pipeline(&node->pipeline, false, s);
            free(s);
            g_last_status = ret;
            return ret;
        }
        case NODE_AND_OR: {
            int ret = exec_and_or(&node->and_or);
            g_last_status = ret;
            return ret;
        }
        case NODE_LIST: {
            int ret = exec_list(&node->list);
            g_last_status = ret;
            return ret;
        }
    }
    return 0;
}
