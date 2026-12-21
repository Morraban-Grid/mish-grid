#include "jobs.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

typedef enum { JOB_FREE, JOB_RUNNING, JOB_DONE } JobState;

typedef struct {
    pid_t pid;
    JobState state;
    int status;    /* shell exit status, valid once DONE */
    char *cmdline; /* owned */
} Job;

/* Slot i is job id i + 1, so a new job always gets the smallest free id. */
static Job table[MAX_JOBS];

/* ---- helpers --------------------------------------------------------------- */

/* Copy of `line` without surrounding whitespace and without one trailing '&'. */
static char *make_cmdline(const char *line)
{
    size_t len = strlen(line);

    while (len > 0 && isspace((unsigned char)line[len - 1]))
        len--;
    if (len > 0 && line[len - 1] == '&')
        len--;
    while (len > 0 && isspace((unsigned char)line[len - 1]))
        len--;
    while (len > 0 && isspace((unsigned char)*line)) {
        line++;
        len--;
    }

    char *copy = malloc(len + 1);
    if (copy != NULL) {
        memcpy(copy, line, len);
        copy[len] = '\0';
    }
    return copy;
}

static void job_release(Job *j)
{
    free(j->cmdline);
    memset(j, 0, sizeof *j); /* state JOB_FREE */
}

/* ---- table ----------------------------------------------------------------- */

bool jobs_full(void)
{
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (table[i].state == JOB_FREE)
            return false;
    }
    return true;
}

int jobs_add(pid_t pid, const char *line)
{
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (table[i].state != JOB_FREE)
            continue;
        char *cmdline = make_cmdline(line);
        if (cmdline == NULL)
            return -1;
        table[i].pid = pid;
        table[i].state = JOB_RUNNING;
        table[i].status = 0;
        table[i].cmdline = cmdline;
        return (int)i + 1;
    }
    return -1;
}

void jobs_mark_done(pid_t pid, int status)
{
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (table[i].state == JOB_RUNNING && table[i].pid == pid) {
            table[i].state = JOB_DONE;
            table[i].status = status;
            return;
        }
    }
}

int job_status_from_wait(int wstatus)
{
    if (WIFEXITED(wstatus))
        return WEXITSTATUS(wstatus);
    if (WIFSIGNALED(wstatus))
        return 128 + WTERMSIG(wstatus);
    return 1;
}

void jobs_reap(void)
{
    int wstatus;
    pid_t pid;

    while ((pid = waitpid(-1, &wstatus, WNOHANG)) > 0)
        jobs_mark_done(pid, job_status_from_wait(wstatus)); /* unknown pids: ignored */
}

bool jobs_have_done(void)
{
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (table[i].state == JOB_DONE)
            return true;
    }
    return false;
}

void jobs_list(FILE *out)
{
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (table[i].state == JOB_RUNNING)
            fprintf(out, "[%zu] Running  %s\n", i + 1, table[i].cmdline);
    }
    fflush(out);
}

void jobs_report_done(FILE *out)
{
    for (size_t i = 0; i < MAX_JOBS; i++) {
        Job *j = &table[i];

        if (j->state != JOB_DONE)
            continue;
        if (j->status == 0)
            fprintf(out, "[%zu] Done  %s\n", i + 1, j->cmdline);
        else
            fprintf(out, "[%zu] Exit %d  %s\n", i + 1, j->status, j->cmdline);
        job_release(j);
    }
    fflush(out);
}

void jobs_clear(void)
{
    for (size_t i = 0; i < MAX_JOBS; i++)
        job_release(&table[i]);
}
