%code requires {
    #include "shell.h"
}

%{
/* parser grammar: builds a Pipeline struct instead of executing inside actions */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shell.h"

int yylex(void);
void yyerror(const char *s);

Pipeline *parsed_pipeline = NULL;
%}

%define parse.error verbose

%union {
    char *str;
    int flag;
    Command *cmd;
    Pipeline *pipe;
}

%token <str> WORD
%token PIPE REDIR_IN REDIR_OUT REDIR_APPEND BG ASSIGN NEWLINE

%type <flag> opt_bg
%type <cmd> simple_cmd
%type <pipe> pipeline assignment

/* free discarded tokens/nodes if parsing stops on a syntax error */
%destructor { free($$); } <str>
%destructor { if ($$) free_command($$); } <cmd>
%destructor { if ($$) free_pipeline($$); } <pipe>

%start input

%%

input:
      %empty
    | line
    ;

line:
    NEWLINE {
        parsed_pipeline = NULL;
    }
    | assignment NEWLINE {
        parsed_pipeline = $1;
        $1 = NULL;
    }
    | pipeline opt_bg NEWLINE {
        $1->background = $2;
        parsed_pipeline = $1;
        $1 = NULL;
    }
    | error NEWLINE {
        /* This buffer holds one line. Report failure to main, which
         * records status 2 and starts a new parse at the next prompt. */
        parsed_pipeline = NULL;
        YYABORT;
    }
    ;

opt_bg:
    %empty { $$ = 0; }
    | BG { $$ = 1; }
    ;

assignment:
    WORD ASSIGN WORD {
        Command *c = create_command();
        c->var_name = $1;
        c->var_value = $3;
        $$ = create_pipeline(c, NULL);
    }
    | WORD ASSIGN {
        /* handles empty value like FOO= */
        Command *c = create_command();
        c->var_name = $1;
        c->var_value = strdup("");
        if (!c->var_value) {
            perror("minishell: strdup");
            exit(EXIT_FAILURE);
        }
        $$ = create_pipeline(c, NULL);
    }
    ;

pipeline:
    simple_cmd {
        $$ = create_pipeline($1, NULL);
    }
    | simple_cmd PIPE simple_cmd {
        $$ = create_pipeline($1, $3);
    }
    ;

/* A redirection consumes a filename without adding it to argv.
 * Arguments may also follow a redirection. */
simple_cmd:
    WORD {
        $$ = create_command();
        add_arg($$, $1);
    }
    | simple_cmd WORD {
        add_arg($1, $2);
        $$ = $1;
    }
    | simple_cmd REDIR_IN WORD {
        /* replace earlier redirection if the user gave more than one */
        free($1->infile);
        $1->infile = $3;
        $$ = $1;
    }
    | simple_cmd REDIR_OUT WORD {
        free($1->outfile);
        $1->outfile = $3;
        $1->append = 0;
        $$ = $1;
    }
    | simple_cmd REDIR_APPEND WORD {
        free($1->outfile);
        $1->outfile = $3;
        $1->append = 1;
        $$ = $1;
    }
    ;

%%

/* print parser error and let main loop keep running */
void yyerror(const char *s) {
    fprintf(stderr, "minishell: %s\n", s);
}

/* allocates an empty Command with space for 8 args initially */
Command *create_command(void) {
    Command *cmd = calloc(1, sizeof(Command));
    if (!cmd) {
        perror("minishell: calloc");
        exit(EXIT_FAILURE);
    }
    cmd->capacity = 8;
    cmd->argv = calloc((size_t)cmd->capacity, sizeof(char *));
    if (!cmd->argv) {
        perror("minishell: calloc");
        exit(EXIT_FAILURE);
    }
    return cmd;
}

/* doubles argv when full and keeps trailing NULL for execvp */
void add_arg(Command *cmd, char *arg) {
    if (cmd->argc + 1 >= cmd->capacity) {
        cmd->capacity *= 2;
        char **new_argv = realloc(cmd->argv, (size_t)cmd->capacity * sizeof(char *));
        if (!new_argv) {
            perror("minishell: realloc");
            exit(EXIT_FAILURE);
        }
        cmd->argv = new_argv;
    }
    cmd->argv[cmd->argc++] = arg;
    cmd->argv[cmd->argc] = NULL;
}

/* groups one command, or cmd1 and cmd2 for a single pipe */
Pipeline *create_pipeline(Command *cmd1, Command *cmd2) {
    Pipeline *p = calloc(1, sizeof(Pipeline));
    if (!p) {
        perror("minishell: calloc");
        exit(EXIT_FAILURE);
    }
    p->cmd1 = cmd1;
    p->cmd2 = cmd2;
    return p;
}

/* frees all strings owned by a Command before freeing the struct */
void free_command(Command *cmd) {
    if (!cmd) return;
    for (int i = 0; i < cmd->argc; i++) {
        free(cmd->argv[i]);
    }
    free(cmd->argv);
    free(cmd->infile);
    free(cmd->outfile);
    free(cmd->var_name);
    free(cmd->var_value);
    free(cmd);
}

/* frees both commands in a parsed line */
void free_pipeline(Pipeline *p) {
    if (!p) return;
    free_command(p->cmd1);
    free_command(p->cmd2);
    free(p);
}
