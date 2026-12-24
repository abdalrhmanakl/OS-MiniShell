/* executes parsed pipelines: env expansion, redirections, forks, and pipes */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "builtins.h"
#include "executor.h"

/* Grow the expansion buffer geometrically and keep it NUL-terminated. */
static void append_str(char **buf, size_t *len, size_t *cap, const char *s, size_t slen) {
    if (*len + slen + 1 > *cap) {
        size_t new_cap = (*cap == 0) ? 64 : *cap;
        while (*len + slen + 1 > new_cap) {
            new_cap *= 2;
        }
        char *tmp = realloc(*buf, new_cap);
        if (!tmp) {
            perror("minishell: realloc");
            exit(EXIT_FAILURE);
        }
        *buf = tmp;
        *cap = new_cap;
    }
    memcpy(*buf + *len, s, slen);
    *len += slen;
    (*buf)[*len] = '\0';
}

/* expands $VAR and $? inside one token; undefined names turn into "" */
static char *expand_vars(const char *src, int last_status) {
    size_t len = 0;
    size_t cap = strlen(src) + 16;
    char *out = malloc(cap);
    if (!out) {
        perror("minishell: malloc");
        exit(EXIT_FAILURE);
    }
    out[0] = '\0';

    for (size_t i = 0; src[i] != '\0'; ) {
        if (src[i] == '$') {
            if (src[i + 1] == '?') {
                char num[16];
                int n = snprintf(num, sizeof(num), "%d", last_status);
                append_str(&out, &len, &cap, num, (size_t)n);
                i += 2;
                continue;
            }
            if (isalpha((unsigned char)src[i + 1]) || src[i + 1] == '_') {
                size_t start = i + 1;
                size_t end = start;
                while (isalnum((unsigned char)src[end]) || src[end] == '_') {
                    end++;
                }
                size_t vlen = end - start;
                char *name = malloc(vlen + 1);
                if (!name) {
                    perror("minishell: malloc");
                    exit(EXIT_FAILURE);
                }
                memcpy(name, src + start, vlen);
                name[vlen] = '\0';
                const char *val = getenv(name);
                free(name);
                if (val) {
                    append_str(&out, &len, &cap, val, strlen(val));
                }
                i = end;
                continue;
            }
        }
        append_str(&out, &len, &cap, &src[i], 1);
        i++;
    }
    return out;
}

/* Replace owned strings only after the grammar has identified operators. */
static void expand_command(Command *cmd, int last_status) {
    if (!cmd) return;
    for (int i = 0; i < cmd->argc; i++) {
        char *expanded = expand_vars(cmd->argv[i], last_status);
        free(cmd->argv[i]);
        cmd->argv[i] = expanded;
    }
    if (cmd->infile) {
        char *expanded = expand_vars(cmd->infile, last_status);
        free(cmd->infile);
        cmd->infile = expanded;
    }
    if (cmd->outfile) {
        char *expanded = expand_vars(cmd->outfile, last_status);
        free(cmd->outfile);
        cmd->outfile = expanded;
    }
    if (cmd->var_value) {
        char *expanded = expand_vars(cmd->var_value, last_status);
        free(cmd->var_value);
        cmd->var_value = expanded;
    }
}

/* Shell names start with a letter or underscore. Digits can follow. */
static int valid_var_name(const char *name) {
    if (!name || !(isalpha((unsigned char)name[0]) || name[0] == '_')) {
        return 0;
    }
    for (size_t i = 1; name[i] != '\0'; i++) {
        if (!(isalnum((unsigned char)name[i]) || name[i] == '_')) {
            return 0;
        }
    }
    return 1;
}

/* Assign in the parent so the next fork inherits the value. */
static int run_assignment(const Command *cmd) {
    if (!valid_var_name(cmd->var_name)) {
        fprintf(stderr, "minishell: %s: invalid variable name\n", cmd->var_name);
        return 1;
    }
    if (setenv(cmd->var_name, cmd->var_value, 1) != 0) {
        perror("minishell: setenv");
        return 1;
    }
    return 0;
}

/* returns -1 on error so the caller does not exec or run the command */
static int apply_redirections(const Command *cmd) {
    if (cmd->infile) {
        int fd = open(cmd->infile, O_RDONLY);
        if (fd < 0) {
            fprintf(stderr, "minishell: %s: %s\n", cmd->infile, strerror(errno));
            return -1;
        }
        if (dup2(fd, STDIN_FILENO) < 0) {
            perror("minishell: dup2");
            close(fd);
            return -1;
        }
        close(fd);
    }
    if (cmd->outfile) {
        int flags = O_WRONLY | O_CREAT | (cmd->append ? O_APPEND : O_TRUNC);
        int fd = open(cmd->outfile, flags, 0644);
        if (fd < 0) {
            fprintf(stderr, "minishell: %s: %s\n", cmd->outfile, strerror(errno));
            return -1;
        }
        if (dup2(fd, STDOUT_FILENO) < 0) {
            perror("minishell: dup2");
            close(fd);
            return -1;
        }
        close(fd);
    }
    return 0;
}

/* saves stdin/stdout so redirected built-ins like "pwd > file" restore the terminal */
static int run_builtin_with_redir(const Command *cmd, int *should_exit, int *exit_code, int last_status) {
    int saved_in = -1;
    int saved_out = -1;
    int status = 1;

    if (cmd->infile) {
        saved_in = dup(STDIN_FILENO);
        if (saved_in < 0) {
            perror("minishell: dup");
            return 1;
        }
    }
    if (cmd->outfile) {
        saved_out = dup(STDOUT_FILENO);
        if (saved_out < 0) {
            perror("minishell: dup");
            if (saved_in >= 0) close(saved_in);
            return 1;
        }
    }

    if (apply_redirections(cmd) == 0) {
        status = run_builtin(cmd, should_exit, exit_code, last_status);
        fflush(stdout);
    }

    if (saved_in >= 0) {
        if (dup2(saved_in, STDIN_FILENO) < 0) {
            perror("minishell: restore stdin");
            status = 1;
        }
        close(saved_in);
    }
    if (saved_out >= 0) {
        if (dup2(saved_out, STDOUT_FILENO) < 0) {
            perror("minishell: restore stdout");
            status = 1;
        }
        close(saved_out);
    }
    return status;
}

/* Decode an exit code or a signal from the packed wait status. */
static int status_from_wait(int wstatus) {
    if (WIFEXITED(wstatus)) return WEXITSTATUS(wstatus);
    if (WIFSIGNALED(wstatus)) return 128 + WTERMSIG(wstatus);
    return 1;
}

/* Wait for a particular child, retrying an interrupted wait. */
static int wait_for_child(pid_t pid) {
    int wstatus;
    while (waitpid(pid, &wstatus, 0) < 0) {
        if (errno != EINTR) {
            perror("minishell: waitpid");
            return 1;
        }
    }
    return status_from_wait(wstatus);
}

/* A background reader must not consume future commands at the prompt. */
static void detach_input(const Command *cmd) {
    if (cmd->infile) return;
    int fd = open("/dev/null", O_RDONLY);
    if (fd < 0 || dup2(fd, STDIN_FILENO) < 0) {
        perror("minishell: background input");
        if (fd >= 0) close(fd);
        _exit(1);
    }
    if (fd != STDIN_FILENO) close(fd);
}

/* runs inside a forked child; uses _exit so parent stdio buffers are not flushed twice */
static void exec_in_child(const Command *cmd, int last_status) {
    /* Restore normal writer termination if the launching process ignored SIGPIPE. */
    signal(SIGPIPE, SIG_DFL);
    if (apply_redirections(cmd) != 0) {
        _exit(1);
    }
    if (cmd->argc == 0 || cmd->argv[0][0] == '\0') {
        _exit(0);
    }
    if (is_builtin(cmd->argv[0])) {
        int dummy_exit = 0;
        int dummy_code = 0;
        int st = run_builtin(cmd, &dummy_exit, &dummy_code, last_status);
        fflush(stdout);
        fflush(stderr);
        _exit(st);
    }
    execvp(cmd->argv[0], cmd->argv);
    int err = errno;
    fprintf(stderr, "minishell: %s: %s\n", cmd->argv[0], strerror(err));
    _exit((err == ENOENT) ? 127 : 126);
}

/* A foreground built-in can update the shell. Other commands need a child. */
static int run_single(const Command *cmd, int background, int *should_exit, int *exit_code, int last_status) {
    if (cmd->argc == 0 || (cmd->argv[0][0] == '\0' && !cmd->infile && !cmd->outfile)) {
        return 0;
    }
    if (!background && is_builtin(cmd->argv[0])) {
        return run_builtin_with_redir(cmd, should_exit, exit_code, last_status);
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("minishell: fork");
        return 1;
    }
    if (pid == 0) {
        if (background) detach_input(cmd);
        exec_in_child(cmd, last_status);
    }
    if (background) {
        printf("[bg %d]\n", (int)pid);
        return 0;
    }
    return wait_for_child(pid);
}

/* Start both children before waiting. A full pipe needs a live reader. */
static int run_pipe(const Command *cmd1, const Command *cmd2, int background, int last_status) {
    int pipefd[2];
    if (pipe(pipefd) < 0) {
        perror("minishell: pipe");
        return 1;
    }

    pid_t pid1 = fork();
    if (pid1 < 0) {
        perror("minishell: fork");
        close(pipefd[0]);
        close(pipefd[1]);
        return 1;
    }
    if (pid1 == 0) {
        close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) < 0) {
            perror("minishell: dup2");
            close(pipefd[1]);
            _exit(1);
        }
        close(pipefd[1]);
        if (background) detach_input(cmd1);
        exec_in_child(cmd1, last_status);
    }

    pid_t pid2 = fork();
    if (pid2 < 0) {
        perror("minishell: fork");
        close(pipefd[0]);
        close(pipefd[1]);
        wait_for_child(pid1);
        return 1;
    }
    if (pid2 == 0) {
        close(pipefd[1]);
        if (dup2(pipefd[0], STDIN_FILENO) < 0) {
            perror("minishell: dup2");
            close(pipefd[0]);
            _exit(1);
        }
        close(pipefd[0]);
        exec_in_child(cmd2, last_status);
    }

    /* parent has to close both ends or cmd2 will block waiting for EOF */
    close(pipefd[0]);
    close(pipefd[1]);

    if (background) {
        printf("[bg %d %d]\n", (int)pid1, (int)pid2);
        return 0;
    }

    /* Both must finish. The right-hand command sets the pipeline status. */
    wait_for_child(pid1);
    return wait_for_child(pid2);
}

/* clean up finished background children without blocking the prompt */
void reap_background(void) {
    int status;
    pid_t pid;
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        printf("[done %d]\n", (int)pid);
    }
}

/* Expand once, then select the execution path for this parsed line. */
int execute_pipeline(Pipeline *p, int *should_exit, int *exit_code, int last_status) {
    if (!p || !p->cmd1) return last_status;

    expand_command(p->cmd1, last_status);
    if (p->cmd2) {
        expand_command(p->cmd2, last_status);
        return run_pipe(p->cmd1, p->cmd2, p->background, last_status);
    }
    if (p->cmd1->var_name) {
        return run_assignment(p->cmd1);
    }
    return run_single(p->cmd1, p->background, should_exit, exit_code, last_status);
}
