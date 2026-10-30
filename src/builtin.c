#include "builtin.h"
#include "jobs.h"
#include "redir.h"

int g_last_status = 0;
static bool g_exit_warning_shown = false;

bool builtin_is_builtin(const char *name) {
    if (!name) return false;
    return strcmp(name, "cd") == 0 ||
           strcmp(name, "pwd") == 0 ||
           strcmp(name, "echo") == 0 ||
           strcmp(name, "help") == 0 ||
           strcmp(name, "exit") == 0 ||
           strcmp(name, "jobs") == 0 ||
           strcmp(name, "fg") == 0 ||
           strcmp(name, "bg") == 0 ||
           strcmp(name, "kill") == 0 ||
           strcmp(name, "wait") == 0 ||
           strcmp(name, "exec") == 0;
}

static int builtin_cd(int argc, char **argv) {
    if (argc > 2) {
        mysh_error("cd", "too many arguments");
        return 1;
    }

    const char *target = NULL;
    if (argc == 1) {
        target = getenv("HOME");
        if (!target || !*target) {
            mysh_error("cd", "HOME not set");
            return 1;
        }
    } else {
        target = argv[1];
    }

    if (chdir(target) < 0) {
        mysh_error_system("cd", target);
        return 1;
    }
    return 0;
}

static int builtin_pwd(int argc, char **argv) {
    (void)argc;
    (void)argv;
    char cwd[4096];
    if (getcwd(cwd, sizeof(cwd))) {
        printf("%s\n", cwd);
        fflush(stdout);
        return 0;
    } else {
        mysh_error_system("pwd", NULL);
        return 1;
    }
}

static int builtin_echo(int argc, char **argv) {
    bool no_newline = false;
    int i = 1;

    while (i < argc && strcmp(argv[i], "-n") == 0) {
        no_newline = true;
        i++;
    }

    for (; i < argc; i++) {
        fputs(argv[i], stdout);
        if (i + 1 < argc) {
            putchar(' ');
        }
    }

    if (!no_newline) {
        putchar('\n');
    }
    fflush(stdout);
    return 0;
}

static int builtin_help(int argc, char **argv) {
    (void)argc;
    (void)argv;
    printf("mysh - Unix/Linux Command Interpreter\n");
    printf("Supported built-in commands:\n");
    printf("  cd [dir]                Change the current directory (default: $HOME)\n");
    printf("  pwd                     Print the absolute path of current working directory\n");
    printf("  echo [-n] [args...]     Print arguments separated by space\n");
    printf("  help                    Display this help message\n");
    printf("  exit [code]             Exit the shell with given exit code (default: last status)\n");
    printf("  jobs                    List all active background and stopped jobs\n");
    printf("  fg [%%n]                Bring job to foreground\n");
    printf("  bg [%%n]                Resume stopped job in background\n");
    printf("  kill [-s SIG | -SIG] id Send signal to process or job (%%n)\n");
    printf("  wait [pid|%%n]           Wait for background job or process\n");
    printf("  exec [cmd [args...]]    Replace the shell process with cmd\n");
    fflush(stdout);
    return 0;
}

static int builtin_exit(int argc, char **argv) {
    if (jobs_has_stopped() && !g_exit_warning_shown) {
        fprintf(stderr, "mysh: there are stopped jobs.\n");
        g_exit_warning_shown = true;
        return 1;
    }

    int code = g_last_status;
    if (argc > 1) {
        char *endptr;
        long val = strtol(argv[1], &endptr, 10);
        if (*endptr != '\0') {
            mysh_error("exit", "%s: numeric argument required", argv[1]);
            exit(2);
        }
        code = (int)(val & 0xFF);
    } else {
        code = code & 0xFF;
    }

    exit(code);
}

static int builtin_exec(int argc, char **argv, Redirection *redirs) {
    if (argc == 1) {
        // Redirections remain permanent on the shell process
        if (redirs) {
            if (redir_apply(redirs, NULL, NULL) != 0) {
                return 1;
            }
        }
        return 0;
    }

    // Apply redirections before replacing the image
    if (redirs) {
        if (redir_apply(redirs, NULL, NULL) != 0) {
            exit(1);
        }
    }

    execvp(argv[1], &argv[1]);
    mysh_error_system("exec", argv[1]);
    int err = (errno == ENOENT) ? STATUS_CMD_NOT_FOUND : STATUS_CANNOT_EXEC;
    exit(err);
}

int builtin_execute(int argc, char **argv, Redirection *redirs) {
    if (argc == 0 || !argv || !argv[0]) return 0;

    int saved_stdin = -1;
    int saved_stdout = -1;

    bool is_exec = (strcmp(argv[0], "exec") == 0);

    if (redirs && !is_exec) {
        if (redir_apply(redirs, &saved_stdin, &saved_stdout) != 0) {
            redir_restore(saved_stdin, saved_stdout);
            return 1;
        }
    }

    int ret = 0;
    const char *cmd = argv[0];

    if (strcmp(cmd, "cd") == 0) {
        ret = builtin_cd(argc, argv);
    } else if (strcmp(cmd, "pwd") == 0) {
        ret = builtin_pwd(argc, argv);
    } else if (strcmp(cmd, "echo") == 0) {
        ret = builtin_echo(argc, argv);
    } else if (strcmp(cmd, "help") == 0) {
        ret = builtin_help(argc, argv);
    } else if (strcmp(cmd, "exit") == 0) {
        ret = builtin_exit(argc, argv);
    } else if (strcmp(cmd, "jobs") == 0) {
        ret = builtin_jobs(argc, argv);
    } else if (strcmp(cmd, "fg") == 0) {
        ret = builtin_fg(argc, argv);
    } else if (strcmp(cmd, "bg") == 0) {
        ret = builtin_bg(argc, argv);
    } else if (strcmp(cmd, "kill") == 0) {
        ret = builtin_kill(argc, argv);
    } else if (strcmp(cmd, "wait") == 0) {
        ret = builtin_wait(argc, argv);
    } else if (strcmp(cmd, "exec") == 0) {
        ret = builtin_exec(argc, argv, redirs);
    }

    if (redirs && !is_exec) {
        redir_restore(saved_stdin, saved_stdout);
    }

    if (strcmp(cmd, "exit") != 0) {
        g_exit_warning_shown = false;
    }

    return ret;
}
