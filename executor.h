#ifndef EXECUTOR_H
#define EXECUTOR_H

#include "shell.h"

/* Expand words and run a parsed line. The caller retains the pipeline
 * and frees it after this function returns the foreground status. */
int execute_pipeline(Pipeline *p, int *should_exit, int *exit_code, int last_status);

/* Collect completed background jobs without waiting for running ones. */
void reap_background(void);

#endif
