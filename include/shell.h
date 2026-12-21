#ifndef MISH_SHELL_H
#define MISH_SHELL_H

#include <stdbool.h>

/* Interpreter state shared by main, exec and the builtins. */
typedef struct {
    int last_status; /* exit status of the last command ($?) */
    bool exiting;    /* set by the `exit` builtin; the main loop stops when true */
    bool interactive; /* stdin is a TTY: prompt, Ctrl+C handling, async job notices */
} Shell;

#endif /* MISH_SHELL_H */
