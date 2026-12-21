#ifndef MISH_JOBS_H
#define MISH_JOBS_H

#include <stdbool.h>
#include <stdio.h>
#include <sys/types.h>

#define MAX_JOBS 64

/* True when no slot is free (REQ-JOB-02). */
bool jobs_full(void);

/*
 * Register a running background job identified by `pid`. `line` is the raw
 * input line: surrounding whitespace and one trailing '&' are removed to form
 * the stored command line. Returns the job id (smallest free, >= 1) or -1 if
 * the table is full or memory ran out.
 */
int jobs_add(pid_t pid, const char *line);

/* Mark the job with this pid as finished with a shell exit status. Unknown pids are ignored. */
void jobs_mark_done(pid_t pid, int status);

/*
 * Reap every terminated child without blocking (waitpid(-1, WNOHANG)).
 * Known jobs become done; unknown children (earlier stages of a background
 * pipeline) are reaped silently. Never call this while a foreground pipeline is running.
 */
void jobs_reap(void);

/* Print "[id] Running  cmdline" for each running job, in id order (REQ-JOB-01). */
void jobs_list(FILE *out);

/* True if at least one finished job still has to be reported. */
bool jobs_have_done(void);

/* Print "[id] Done  cmdline" / "[id] Exit N  cmdline" for finished jobs and free them (REQ-BG-03). */
void jobs_report_done(FILE *out);

/* Forget every job and free its memory. */
void jobs_clear(void);

/* Translate a wait status into a shell exit status: exit code, or 128 + signal (REQ-SIG-04). */
int job_status_from_wait(int wstatus);

#endif /* MISH_JOBS_H */
