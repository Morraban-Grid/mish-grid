#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

#include "exec.h"
#include "jobs.h"
#include "lexer.h"
#include "parser.h"
#include "shell.h"
#include "signals.h"

#define PROMPT "mish> "

static void usage(void)
{
    fprintf(stderr, "usage: mish [-c command]\n");
}

/*
 * One REPL iteration: lex, parse, execute. Everything allocated here is
 * released before returning, on every path (NFR-MEM-02).
 */
static void run_line(Shell *sh, const char *line)
{
    TokenList tokens = {0};
    Pipeline pl = {0};

    LexStatus ls = lexer_run(line, &tokens);
    if (ls != LEX_OK) {
        fprintf(stderr, "mish: %s\n", lexer_strerror(ls));
        sh->last_status = ls == LEX_ERR_NOMEM ? 1 : 2;
        return;
    }

    ParseStatus ps = parser_run(&tokens, &pl);
    tokens_free(&tokens); /* the pipeline owns copies of everything it needs */
    if (ps == PARSE_EMPTY)
        return; /* blank line: $? is left untouched */
    if (ps != PARSE_OK) {
        fprintf(stderr, "mish: %s\n", parser_strerror(ps));
        sh->last_status = ps == PARSE_ERR_NOMEM ? 1 : 2;
        return;
    }

    exec_pipeline(sh, &pl, line);
    pipeline_free(&pl);
}

/* Reap finished children and print their notices. Runs only here, never in a handler. */
static void notify_children(void)
{
    jobs_reap();
    jobs_report_done(stderr);
}

/*
 * Script / piped stdin: reap and report before reading the next line, so a
 * notice always precedes the next command (REQ-BG-03, REQ-SIG-02). SIGCHLD is
 * installed with SA_RESTART here, so getline() is never cut short.
 */
static ssize_t read_line_script(char **line, size_t *cap)
{
    if (signals_take_child_exited())
        notify_children();
    return getline(line, cap, stdin);
}

/*
 * Interactive stdin. SIGINT and SIGCHLD stay blocked while the flags are
 * inspected, and pselect() waits for input with them atomically unblocked: a
 * signal can never slip in between "check the flags" and "block on the
 * terminal". getline() is only called once the terminal has a full line (or
 * EOF), so it never sits half-way through a line when interrupted.
 */
static ssize_t read_line_tty(char **line, size_t *cap)
{
    sigset_t block, old;
    bool need_prompt = true;

    sigemptyset(&block);
    sigaddset(&block, SIGINT);
    sigaddset(&block, SIGCHLD);

    if (signals_take_child_exited())
        notify_children(); /* e.g. a job that finished while the last command ran */

    for (;;) {
        sigprocmask(SIG_BLOCK, &block, &old);
        bool intr = signals_take_sigint();
        bool chld = signals_take_child_exited();

        if (intr || chld) {
            sigprocmask(SIG_SETMASK, &old, NULL);
            if (intr) { /* REQ-SIG-01: drop the line, start a fresh prompt */
                fputc('\n', stderr);
                need_prompt = true;
            }
            if (chld) {
                jobs_reap();
                if (jobs_have_done()) { /* REQ-BG-03: announce it without waiting for Enter */
                    if (!intr)
                        fputc('\n', stderr);
                    jobs_report_done(stderr);
                    need_prompt = true;
                }
            }
            continue;
        }
        if (need_prompt) {
            fputs(PROMPT, stderr); /* stderr, so stdout redirections never capture it */
            fflush(stderr);
            need_prompt = false;
        }

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        int r = pselect(STDIN_FILENO + 1, &rfds, NULL, NULL, NULL, &old);
        int err = errno;
        sigprocmask(SIG_SETMASK, &old, NULL);

        if (r < 0) {
            if (err == EINTR)
                continue; /* a handler ran; the loop above acts on its flag */
            return -1;
        }
        ssize_t n = getline(line, cap, stdin);
        if (n < 0 && ferror(stdin) && errno == EINTR) {
            clearerr(stdin);
            continue;
        }
        return n;
    }
}

/* Read-eval loop over stdin: interactive (REQ-MODE-01) or script (REQ-MODE-02). */
static void repl(Shell *sh)
{
    char *line = NULL;
    size_t cap = 0;

    sh->interactive = isatty(STDIN_FILENO);
    signals_init(sh->interactive);

    while (!sh->exiting) {
        ssize_t n = sh->interactive ? read_line_tty(&line, &cap) : read_line_script(&line, &cap);

        if (n < 0) {
            if (sh->interactive)
                fputc('\n', stderr); /* leave the cursor on a fresh line after Ctrl+D */
            break;                   /* EOF (REQ-MODE-04) */
        }
        run_line(sh, line);
        signals_take_sigint(); /* a SIGINT that arrived during a command was consumed by it */
    }
    free(line);
}

int main(int argc, char **argv)
{
    Shell sh = {0};

    if (argc == 3 && strcmp(argv[1], "-c") == 0) {
        run_line(&sh, argv[2]); /* REQ-MODE-03 */
    } else if (argc == 1) {
        repl(&sh);
    } else {
        usage();
        return 2;
    }
    jobs_clear();
    fflush(stdout);
    return sh.last_status;
}
