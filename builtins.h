#ifndef BUILTINS_H
#define BUILTINS_H

#include "shell.h"

/* Built-ins can change the caller's working directory or request an exit.
 * The return value is the command status. Only exit sets the two flags. */
int is_builtin(const char *name);
int run_builtin(const Command *cmd, int *should_exit, int *exit_code, int last_status);

#endif
