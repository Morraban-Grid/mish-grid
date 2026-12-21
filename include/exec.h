#ifndef MISH_EXEC_H
#define MISH_EXEC_H

#include "parser.h"
#include "shell.h"

/*
 * Execute a parsed pipeline and store its exit status in sh->last_status.
 * Messages for failures go to stderr, prefixed with "mish: ".
 *
 * Foreground: wait for every stage; the status is the last stage's.
 * Background (pl->background): launch without waiting, register a job, print
 * "[id] pid" to stderr and set the status to 0. `line` is the raw input line,
 * used as the job's command line.
 */
void exec_pipeline(Shell *sh, const Pipeline *pl, const char *line);

#endif /* MISH_EXEC_H */
