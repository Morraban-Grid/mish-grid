#ifndef MISH_EXEC_H
#define MISH_EXEC_H

#include "parser.h"
#include "shell.h"

/*
 * Execute a parsed pipeline in the foreground and store its exit status in
 * sh->last_status. Messages for failures go to stderr, prefixed with "mish: ".
 *
 * Supports a single command or an N-stage pipeline. Background jobs (REQ-BG)
 * are rejected with an error and status 1 until milestone 5.
 */
void exec_pipeline(Shell *sh, const Pipeline *pl);

#endif /* MISH_EXEC_H */
