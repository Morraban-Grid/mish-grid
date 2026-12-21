#ifndef MISH_BUILTINS_H
#define MISH_BUILTINS_H

#include <stdbool.h>

#include "parser.h"
#include "shell.h"

/* True if `name` is implemented inside the shell. */
bool builtin_is(const char *name);

/*
 * Run the builtin named by cmd->argv[0] in the current process and return
 * its exit status. Output goes to the current stdout/stderr, so callers
 * apply redirections beforehand. Precondition: builtin_is(cmd->argv[0]).
 */
int builtin_run(Shell *sh, const Command *cmd);

#endif /* MISH_BUILTINS_H */
