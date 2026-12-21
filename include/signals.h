#ifndef MISH_SIGNALS_H
#define MISH_SIGNALS_H

#include <stdbool.h>

/*
 * Install the handlers. They only set flags (async-signal-safe, NFR-SIG-01).
 *
 *  - SIGCHLD is always handled. In interactive mode it is installed without
 *    SA_RESTART so a blocking wait on the terminal can notice it; otherwise
 *    with SA_RESTART so reads from pipes resume transparently.
 *  - SIGINT is handled only when `interactive` (REQ-SIG-01); a non-interactive
 *    mish keeps the default action.
 */
void signals_init(bool interactive);

/* True once per SIGINT received since the last call (read-and-clear, race-free). */
bool signals_take_sigint(void);

/* True once per burst of SIGCHLD since the last call (read-and-clear, race-free). */
bool signals_take_child_exited(void);

#endif /* MISH_SIGNALS_H */
