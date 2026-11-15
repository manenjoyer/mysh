/*
 * builtin.c - Implementation of all required built-in commands:
 * cd, pwd, echo, help, exit, jobs, fg, bg, kill, wait.
 */
#include "builtin.h"
#include <limits.h>

bool builtin_is_known(const char *name) {
    if (!name) return false;
    static const char *const names[] = {
        "cd", "pwd", "echo", "help", "exit",
        "jobs", "fg", "bg", "kill", "wait", NULL
    };
    for (size_t i = 0; names[i]; i++) {
        if (strcmp(name, names[i]) == 0) return true;
    }
    return false;
}

static int builtin_cd(int argc, char **argv) {
    if (argc > 2) {
        mysh_error("cd", "too many arguments");
        return STATUS_SYNTAX_ERROR;
    }
    const char *target = NULL;
    if (argc == 1) {
        target = getenv("HOME");
        if (!target || !*target) {
            mysh_error("cd", "HOME not set");
            return STATUS_ERROR;
        }
    } else {
        target = argv[1];
    }
    if (chdir(target) < 0) {
        mysh_syserror("cd");
        return STATUS_ERROR;
    }
    return STATUS_OK;
}

static int builtin_pwd(int argc) {
    if (argc > 1) {
        mysh_error("pwd", "options and arguments are not supported");
        return STATUS_SYNTAX_ERROR;
    }
    size_t cap = 4096;
    char *buf = safe_malloc(cap);
    while (!getcwd(buf, cap)) {
        if (errno == ERANGE) {
            cap *= 2;
            buf = safe_realloc(buf, cap);
        } else {
            mysh_syserror("pwd");
            free(buf);
            return STATUS_ERROR;
        }
    }
    printf("%s\n", buf);
    fflush(stdout);
    free(buf);
    return STATUS_OK;
}

static int builtin_echo(int argc, char **argv) {
    bool newline = true;
    int i = 1;
    if (i < argc && strcmp(argv[i], "-n") == 0) {
        newline = false;
        i++;
    }
    for (; i < argc; i++) {
        fputs(argv[i], stdout);
        if (i + 1 < argc) {
            putchar(' ');
        }
    }
    if (newline) {
        putchar('\n');
    }
    fflush(stdout);
    return STATUS_OK;
}

static int builtin_help(void) {
    puts("mysh built-in commands:");
    puts("  cd [dir]              Change the current working directory");
    puts("  pwd                   Print the current working directory");
    puts("  echo [-n] [args...]   Print arguments separated by spaces");
    puts("  help                  Display this help message");
    puts("  exit [code]           Exit the shell with status code (0..255)");
    puts("  jobs                  List active jobs");
    puts("  fg [%n]               Move job to the foreground");
    puts("  bg [%n]               Resume stopped job in the background");
    puts("  kill [-s SIG] target  Send a signal to a process or job");
    puts("  wait [pid|%n]         Wait for background jobs to finish");
    fflush(stdout);
    return STATUS_OK;
}

static int builtin_exit(Shell *sh, int argc, char **argv) {
    if (sh->jobs.interactive && jobs_has_stopped(&sh->jobs) && !sh->exit_warned) {
        sh->exit_warned = true;
        fprintf(stderr, "There are stopped jobs.\n");
        return STATUS_ERROR;
    }
    if (argc > 2) {
        mysh_error("exit", "too many arguments");
        return STATUS_ERROR;
    }
    int code = sh->status;
    if (argc == 2) {
        char *end = NULL;
        errno = 0;
        long val = strtol(argv[1], &end, 10);
        if (argv[1][0] == '\0' || *end != '\0' || errno == ERANGE) {
            mysh_error("exit", "%s: numeric argument required", argv[1]);
            sh->exiting = true;
            sh->exit_code = STATUS_SYNTAX_ERROR;
            return STATUS_SYNTAX_ERROR;
        }
        code = (int)((unsigned long)val & 0xFFu);
    }
    sh->exiting = true;
    sh->exit_code = code;
    return code;
}

int builtin_run(Shell *sh, int argc, char **argv) {
    if (argc <= 0 || !argv || !argv[0]) return STATUS_OK;
    const char *cmd = argv[0];

    if (strcmp(cmd, "exit") != 0) {
        sh->exit_warned = false;
    }

    if (strcmp(cmd, "cd") == 0) return builtin_cd(argc, argv);
    if (strcmp(cmd, "pwd") == 0) return builtin_pwd(argc);
    if (strcmp(cmd, "echo") == 0) return builtin_echo(argc, argv);
    if (strcmp(cmd, "help") == 0) return builtin_help();
    if (strcmp(cmd, "exit") == 0) return builtin_exit(sh, argc, argv);
    if (strcmp(cmd, "jobs") == 0) {
        if (argc > 1) {
            mysh_error("jobs", "arguments are not supported");
            return STATUS_SYNTAX_ERROR;
        }
        jobs_print(&sh->jobs);
        return STATUS_OK;
    }
    if (strcmp(cmd, "fg") == 0) {
        if (argc > 2) {
            mysh_error("fg", "too many arguments");
            return STATUS_SYNTAX_ERROR;
        }
        return jobs_fg(&sh->jobs, argc == 2 ? argv[1] : NULL);
    }
    if (strcmp(cmd, "bg") == 0) {
        if (argc > 2) {
            mysh_error("bg", "too many arguments");
            return STATUS_SYNTAX_ERROR;
        }
        return jobs_bg(&sh->jobs, argc == 2 ? argv[1] : NULL);
    }
    if (strcmp(cmd, "kill") == 0) return jobs_kill_builtin(&sh->jobs, argc, argv);
    if (strcmp(cmd, "wait") == 0) return jobs_wait_builtin(&sh->jobs, argc, argv);

    return STATUS_ERROR;
}
