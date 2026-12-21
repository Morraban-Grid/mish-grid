/*
 * Unit tests for the signal flags. Tagged with the REQ-* / NFR-* IDs they verify.
 */
#include <signal.h>
#include <stdio.h>
#include <string.h>

#include "signals.h"

static int passes;
static int failures;

static void report(const char *req, const char *desc, int ok)
{
    if (ok) {
        passes++;
        printf("PASS  %-12s %s\n", req, desc);
    } else {
        failures++;
        printf("FAIL  %-12s %s\n", req, desc);
    }
}

int main(void)
{
    struct sigaction old;

    /* Interactive: SIGINT and SIGCHLD are handled, neither restarts syscalls. */
    signals_init(true);
    sigaction(SIGINT, NULL, &old);
    report("REQ-SIG-01", "interactive: SIGINT has a handler",
           old.sa_handler != SIG_DFL && old.sa_handler != SIG_IGN);
    report("REQ-SIG-01", "interactive: SIGINT interrupts blocking reads (no SA_RESTART)",
           (old.sa_flags & SA_RESTART) == 0);
    sigaction(SIGCHLD, NULL, &old);
    report("REQ-SIG-02", "interactive: SIGCHLD has a handler",
           old.sa_handler != SIG_DFL && old.sa_handler != SIG_IGN);
    report("REQ-SIG-02", "interactive: SIGCHLD interrupts blocking reads (no SA_RESTART)",
           (old.sa_flags & SA_RESTART) == 0);

    /* Flags: set by the handler, taken (and cleared) exactly once. */
    report("REQ-SIG-01", "no SIGINT pending at start", !signals_take_sigint());
    raise(SIGINT);
    report("REQ-SIG-01", "SIGINT sets the flag", signals_take_sigint());
    report("REQ-SIG-01", "taking the flag clears it", !signals_take_sigint());
    report("REQ-SIG-02", "no SIGCHLD pending at start", !signals_take_child_exited());
    raise(SIGCHLD);
    raise(SIGCHLD);
    report("REQ-SIG-02", "SIGCHLD sets the flag", signals_take_child_exited());
    report("REQ-SIG-02", "a burst of SIGCHLD is one notification", !signals_take_child_exited());

    /* Non-interactive: SIGCHLD restarts reads; SIGINT keeps the default action. */
    struct sigaction dfl;
    memset(&dfl, 0, sizeof dfl);
    dfl.sa_handler = SIG_DFL;
    sigemptyset(&dfl.sa_mask);
    sigaction(SIGINT, &dfl, NULL);
    sigaction(SIGCHLD, &dfl, NULL);

    signals_init(false);
    sigaction(SIGCHLD, NULL, &old);
    report("REQ-SIG-02", "script mode: SIGCHLD handled with SA_RESTART",
           old.sa_handler != SIG_DFL && (old.sa_flags & SA_RESTART) != 0);
    sigaction(SIGINT, NULL, &old);
    report("REQ-SIG-01", "script mode: SIGINT keeps its default action", old.sa_handler == SIG_DFL);

    printf("\nsignals: %d passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
