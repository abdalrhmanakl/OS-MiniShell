#ifndef SHELL_H
#define SHELL_H

/* shared structs and helper declarations for the parser and executor */

typedef struct {
    char **argv;       /* NULL-terminated list for execvp */
    int argc;
    int capacity;
    char *infile;      /* set on '<' */
    char *outfile;     /* set on '>' or '>>' */
    int append;        /* 1 for '>>', 0 for '>' */
    char *var_name;    /* non-NULL when the line is NAME=value */
    char *var_value;
} Command;

typedef struct {
    Command *cmd1;
    Command *cmd2;     /* NULL if there is no pipe */
    int background;    /* 1 if line ended with '&' */
} Pipeline;

/* filled by yyparse(), freed in main after the line is handled */
extern Pipeline *parsed_pipeline;

/* Constructors and matching cleanup functions live in shell.y. */
Command *create_command(void);
void add_arg(Command *cmd, char *arg);
Pipeline *create_pipeline(Command *cmd1, Command *cmd2);
void free_command(Command *cmd);
void free_pipeline(Pipeline *p);

#endif
