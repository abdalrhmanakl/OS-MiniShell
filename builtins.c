/* built-in commands that run inside the shell process */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "builtins.h"

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

int is_builtin(const char *name) {
    if (!name) return 0;
    return strcmp(name, "cd") == 0 ||
           strcmp(name, "pwd") == 0 ||
           strcmp(name, "exit") == 0;
}

/* Change the shell directory so later children inherit it. */
static int builtin_cd(const Command *cmd) {
    if (cmd->argc < 2 || cmd->argv[1][0] == '\0') {
        fprintf(stderr, "minishell: cd: missing directory argument\n");
        return 1;
    }
    if (cmd->argc > 2) {
        fprintf(stderr, "minishell: cd: too many arguments\n");
        return 1;
    }
    if (chdir(cmd->argv[1]) != 0) {
        fprintf(stderr, "minishell: cd: %s: %s\n", cmd->argv[1], strerror(errno));
        return 1;
    }
    char current[PATH_MAX];
    if (!getcwd(current, sizeof(current)) || setenv("PWD", current, 1) != 0) {
        perror("minishell: cd: updating PWD");
        return 1;
    }
    return 0;
}

/* Read the actual directory even if the user assigned a value to PWD. */
static int builtin_pwd(const Command *cmd) {
    (void)cmd;
    char buf[PATH_MAX];
    if (!getcwd(buf, sizeof(buf))) {
        perror("minishell: pwd");
        return 1;
    }
    printf("%s\n", buf);
    fflush(stdout);
    return 0;
}

/* parses optional exit code and tells main() to break out so memory gets freed */
static int builtin_exit(const Command *cmd, int *should_exit, int *exit_code, int last_status) {
    if (cmd->argc > 2) {
        fprintf(stderr, "minishell: exit: too many arguments\n");
        return 1;
    }
    int code = last_status;
    if (cmd->argc == 2) {
        char *end = NULL;
        errno = 0;
        long val = strtol(cmd->argv[1], &end, 10);
        if (errno != 0 || end == cmd->argv[1] || *end != '\0') {
            fprintf(stderr, "minishell: exit: %s: numeric argument required\n", cmd->argv[1]);
            code = 2;
        } else {
            code = (int)(val & 0xFF);
        }
    }
    *exit_code = code;
    *should_exit = 1;
    return code;
}

/* Dispatch locally. Inside a pipeline the exit flags are private copies. */
int run_builtin(const Command *cmd, int *should_exit, int *exit_code, int last_status) {
    if (strcmp(cmd->argv[0], "cd") == 0)   return builtin_cd(cmd);
    if (strcmp(cmd->argv[0], "pwd") == 0)  return builtin_pwd(cmd);
    if (strcmp(cmd->argv[0], "exit") == 0) return builtin_exit(cmd, should_exit, exit_code, last_status);
    return 1;
}
