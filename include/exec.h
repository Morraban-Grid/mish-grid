#ifndef MISH_EXEC_H
#define MISH_EXEC_H

#include "parser.h"
#include "shell.h"

/*
 * Execute a parsed pipeline in the foreground and store its exit status in
 * sh->last_status. Messages for failures go to stderr, prefixed with "mish: ".
 *
 * Milestone 3 supports a single command; pipelines (REQ-PIPE) and background
 * jobs (REQ-BG) are rejected with an error and status 1 until their milestones.
 */
void exec_pipeline(Shell *sh, const Pipeline *pl);

#endif /* MISH_EXEC_H */
