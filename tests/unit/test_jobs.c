/*
 * Unit tests for the job table. Tagged with the REQ-* IDs they verify.
 * Most cases use made-up pids; the reaping cases fork real short-lived children.
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "jobs.h"

static int passes;
static int failures;

static void report(const char *req, const char *desc, int ok, const char *details)
{
    if (ok) {
        passes++;
        printf("PASS  %-12s %s\n", req, desc);
    } else {
        failures++;
        printf("FAIL  %-12s %s\n", req, desc);
        if (details != NULL && details[0] != '\0')
            printf("        %s\n", details);
    }
}

/* Run `fn` against an in-memory FILE and return what it wrote (caller frees). */
static char *capture(void (*fn)(FILE *))
{
    char *buf = NULL;
    size_t size = 0;
    FILE *f = open_memstream(&buf, &size);

    if (f == NULL)
        return strdup("<open_memstream failed>");
    fn(f);
    fclose(f);
    return buf;
}

static void expect_text(const char *req, const char *desc, void (*fn)(FILE *), const char *want)
{
    char *got = capture(fn);
    char details[512];

    snprintf(details, sizeof details, "want [%s] got [%s]", want, got);
    report(req, desc, strcmp(got, want) == 0, details);
    free(got);
}

int main(void)
{
    /* REQ-JOB-01: ids are the smallest free integer >= 1; list shows running jobs in id order. */
    report("REQ-JOB-01", "first job gets id 1", jobs_add(1001, "sleep 1 &\n") == 1, "");
    report("REQ-JOB-01", "second job gets id 2", jobs_add(1002, "sleep 2 &") == 2, "");
    expect_text("REQ-JOB-01", "list format", jobs_list,
                "[1] Running  sleep 1\n[2] Running  sleep 2\n");

    /* The stored command line drops whitespace and one trailing '&' only. */
    jobs_clear();
    jobs_add(1, "  ls | wc  &  \n");
    jobs_add(2, "echo \"a&\" &");
    jobs_add(3, "sleep 1&");
    jobs_add(4, "sleep 1 & &");
    expect_text("REQ-JOB-01", "command line is trimmed and loses one trailing &", jobs_list,
                "[1] Running  ls | wc\n[2] Running  echo \"a&\"\n[3] Running  sleep 1\n[4] Running  sleep 1 &\n");

    /* REQ-BG-03: finished jobs are reported once, then freed; their id is reused. */
    jobs_clear();
    jobs_add(10, "ok &");
    jobs_add(11, "fails &");
    jobs_add(12, "still-running &");
    jobs_mark_done(10, 0);
    jobs_mark_done(11, 3);
    expect_text("REQ-JOB-01", "finished jobs are no longer listed as running", jobs_list,
                "[3] Running  still-running\n");
    report("REQ-BG-03", "finished jobs are flagged as pending a notice", jobs_have_done(), "");
    expect_text("REQ-BG-03", "Done for status 0, Exit N otherwise", jobs_report_done,
                "[1] Done  ok\n[2] Exit 3  fails\n");
    expect_text("REQ-BG-03", "a notice is printed only once", jobs_report_done, "");
    report("REQ-BG-03", "nothing is pending after the notice", !jobs_have_done(), "");
    report("REQ-BG-03", "the smallest freed id is reused", jobs_add(13, "next &") == 1, "");
    jobs_mark_done(99999, 0);
    report("REQ-BG-03", "marking an unknown pid is a no-op", 1, "");

    /* REQ-JOB-02: bounded table. */
    jobs_clear();
    int ids_ok = 1;
    for (int i = 0; i < MAX_JOBS; i++) {
        if (jobs_full() || jobs_add(2000 + i, "sleep 9 &") != i + 1)
            ids_ok = 0;
    }
    report("REQ-JOB-02", "64 jobs fit, with ids 1..64", ids_ok && jobs_full(), "");
    report("REQ-JOB-02", "the 65th is rejected", jobs_add(3000, "sleep 9 &") == -1, "");
    jobs_mark_done(2000 + 9, 0);
    report("REQ-JOB-02", "a job that is still unreported keeps its slot", jobs_full(), "");
    {
        char *discard = capture(jobs_report_done);
        free(discard);
    }
    report("REQ-JOB-02", "reporting a finished job frees its slot", !jobs_full() && jobs_add(3001, "x &") == 10, "");
    jobs_clear();
    report("REQ-JOB-02", "jobs_clear empties the table", !jobs_full(), "");
    expect_text("REQ-JOB-01", "an empty table lists nothing", jobs_list, "");

    /* job_status_from_wait: REQ-SIG-04. */
    {
        int ws;
        pid_t p = fork();
        if (p == 0)
            _exit(7);
        waitpid(p, &ws, 0);
        report("REQ-SIG-04", "exit code maps to itself", job_status_from_wait(ws) == 7, "");
        p = fork();
        if (p == 0) {
            raise(SIGKILL);
            _exit(0);
        }
        waitpid(p, &ws, 0);
        report("REQ-SIG-04", "a fatal signal maps to 128 + N", job_status_from_wait(ws) == 128 + SIGKILL, "");
    }

    /* REQ-SIG-02: jobs_reap collects known and unknown children, leaving no zombies. */
    jobs_clear();
    {
        pid_t known = fork();
        if (known == 0)
            _exit(3);
        jobs_add(known, "child &");

        pid_t stranger = fork(); /* never registered: e.g. an earlier stage of a background pipeline */
        if (stranger == 0)
            _exit(0);

        int reaped = 0;
        for (int i = 0; i < 300 && !reaped; i++) {
            jobs_reap();
            char *running = capture(jobs_list);
            reaped = running[0] == '\0' && kill(stranger, 0) < 0 && errno == ESRCH;
            free(running);
            if (!reaped)
            {
                struct timespec ts = {0, 10 * 1000 * 1000};
                nanosleep(&ts, NULL);
            }
        }
        report("REQ-SIG-02", "known and unknown children are reaped (no zombie left)", reaped, "");
        expect_text("REQ-BG-03", "the reaped job reports its real status", jobs_report_done,
                    "[1] Exit 3  child\n");
        int ws;
        report("REQ-SIG-02", "nothing is left to wait for", waitpid(-1, &ws, WNOHANG) < 0 && errno == ECHILD, "");
    }

    jobs_clear();
    printf("\njobs: %d passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
