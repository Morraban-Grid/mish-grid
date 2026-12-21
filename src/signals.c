#include "signals.h"

#include <signal.h>
#include <string.h>

/*
 * The handlers below do the only thing that is async-signal-safe and enough:
 * store 1 into a volatile sig_atomic_t. No stdio, no malloc, no job table
 * (NFR-SIG-01). All real work happens in the main loop.
 */
static volatile sig_atomic_t sigint_received;
static volatile sig_atomic_t child_exited;

static void on_sigint(int signo)
{
    (void)signo;
    sigint_received = 1;
}

static void on_sigchld(int signo)
{
    (void)signo;
    child_exited = 1;
}

void signals_init(bool interactive)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof sa);
    sigemptyset(&sa.sa_mask);

    sa.sa_handler = on_sigchld;
    sa.sa_flags = SA_NOCLDSTOP | (interactive ? 0 : SA_RESTART);
    sigaction(SIGCHLD, &sa, NULL);

    if (interactive) {
        sa.sa_handler = on_sigint;
        sa.sa_flags = 0; /* no SA_RESTART: a blocked wait must notice Ctrl+C */
        sigaction(SIGINT, &sa, NULL);
    }
}

/* Read and clear a flag with SIGINT/SIGCHLD blocked, so a signal landing in between is not lost. */
static bool take_flag(volatile sig_atomic_t *flag)
{
    sigset_t block, old;
    bool was_set;

    sigemptyset(&block);
    sigaddset(&block, SIGINT);
    sigaddset(&block, SIGCHLD);
    sigprocmask(SIG_BLOCK, &block, &old);
    was_set = *flag != 0;
    *flag = 0;
    sigprocmask(SIG_SETMASK, &old, NULL);
    return was_set;
}

bool signals_take_sigint(void)
{
    return take_flag(&sigint_received);
}

bool signals_take_child_exited(void)
{
    return take_flag(&child_exited);
}
