/* prompt loop: reads lines, parses via flex/bison, runs executor, frees memory */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shell.h"
#include "executor.h"

typedef struct yy_buffer_state *YY_BUFFER_STATE;
extern YY_BUFFER_STATE yy_scan_string(const char *str);
extern void yy_delete_buffer(YY_BUFFER_STATE buffer);
extern int yylex_destroy(void);
extern int yyparse(void);

/* skip lines that are empty or only spaces/tabs */
static int is_blank_line(const char *line) {
    for (size_t i = 0; line[i] != '\0'; i++) {
        if (!isspace((unsigned char)line[i])) {
            return 0;
        }
    }
    return 1;
}

int main(void) {
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    int should_exit = 0;
    int exit_code = 0;
    int last_status = 0;

    /* Do not prefetch input meant for a program that reads stdin. */
    setvbuf(stdin, NULL, _IONBF, 0);
    while (1) {
        reap_background();
        printf("minishell> ");
        fflush(stdout);

        /* Ctrl-D returns -1 here */
        errno = 0;
        len = getline(&line, &cap, stdin);
        if (len == -1) {
            if (feof(stdin)) {
                printf("\n");
                exit_code = last_status;
            } else if (errno == EINTR) {
                clearerr(stdin);
                continue;
            } else {
                perror("minishell: getline");
                exit_code = 1;
            }
            break;
        }

        if (is_blank_line(line)) {
            continue;
        }

        /* grammar expects a trailing '\n', even if stdin hit EOF without one */
        char *parse_buf = line;
        char *temp_buf = NULL;
        if (len > 0 && line[len - 1] != '\n') {
            temp_buf = malloc((size_t)len + 2);
            if (!temp_buf) {
                perror("minishell: malloc");
                last_status = 1;
                continue;
            }
            memcpy(temp_buf, line, (size_t)len);
            temp_buf[len] = '\n';
            temp_buf[len + 1] = '\0';
            parse_buf = temp_buf;
        }

        /* fresh string buffer per line so syntax errors do not spill into the next prompt */
        YY_BUFFER_STATE buf = yy_scan_string(parse_buf);
        parsed_pipeline = NULL;
        int parse_status = yyparse();
        yy_delete_buffer(buf);
        free(temp_buf);

        if (parse_status != 0) {
            last_status = 2;
            free_pipeline(parsed_pipeline);
            parsed_pipeline = NULL;
            continue;
        }
        if (parsed_pipeline) {
            last_status = execute_pipeline(parsed_pipeline, &should_exit, &exit_code, last_status);
            free_pipeline(parsed_pipeline);
            parsed_pipeline = NULL;
        }

        if (should_exit) {
            break;
        }
    }

    free(line);
    yylex_destroy();
    return exit_code;
}
