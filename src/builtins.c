#include "builtins.h"

#include "jobs.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ---- helpers --------------------------------------------------------------- */

/* getcwd() into a heap buffer of any size. Caller frees; NULL on error (errno set). */
static char *current_dir(void)
{
    size_t cap = 256;

    for (;;) {
        char *buf = malloc(cap);
        if (buf == NULL)
            return NULL;
        if (getcwd(buf, cap) != NULL)
            return buf;
        free(buf);
        if (errno != ERANGE)
            return NULL;
        cap *= 2;
    }
}

/* ---- builtins -------------------------------------------------------------- */

static int bi_pwd(Shell *sh, const Command *cmd)
{
    (void)sh;
    (void)cmd;
    char *dir = current_dir();

    if (dir == NULL) {
        fprintf(stderr, "mish: pwd: %s\n", strerror(errno));
        return 1;
    }
    printf("%s\n", dir);
    free(dir);
    return 0;
}

static int bi_cd(Shell *sh, const Command *cmd)
{
    (void)sh;
    const char *target;

    if (cmd->argc == 1) {
        target = getenv("HOME");
        if (target == NULL || target[0] == '\0') {
            fprintf(stderr, "mish: cd: HOME not set\n");
            return 1;
        }
    } else if (cmd->argc == 2) {
        target = cmd->argv[1];
    } else {
        fprintf(stderr, "mish: cd: too many arguments\n");
        return 1;
    }

    char *old = current_dir(); /* may fail if the cwd was removed; then OLDPWD is left alone */

    if (chdir(target) != 0) {
        fprintf(stderr, "mish: cd: %s: %s\n", target, strerror(errno));
        free(old);
        return 1;
    }
    char *now = current_dir();

    if (old != NULL)
        setenv("OLDPWD", old, 1);
    if (now != NULL)
        setenv("PWD", now, 1);
    free(old);
    free(now);
    return 0;
}

static int bi_jobs(Shell *sh, const Command *cmd)
{
    (void)sh;
    (void)cmd;
    jobs_reap(); /* so a job that just finished is not listed as running */
    jobs_list(stdout);
    return 0;
}

/* Parse a whole-string decimal integer. Returns 0 and sets *out on success. */
static int parse_int(const char *s, long *out)
{
    char *end;

    errno = 0;
    long v = strtol(s, &end, 10);
    if (s[0] == '\0' || *end != '\0' || errno == ERANGE)
        return -1;
    *out = v;
    return 0;
}

static int bi_exit(Shell *sh, const Command *cmd)
{
    long code = 0;

    if (cmd->argc > 2) {
        fprintf(stderr, "mish: exit: too many arguments\n");
        return 1;
    }
    if (cmd->argc == 2 && parse_int(cmd->argv[1], &code) != 0) {
        fprintf(stderr, "mish: exit: %s: numeric argument required\n", cmd->argv[1]);
        return 2;
    }
    sh->exiting = true;
    return (int)(code & 0xFF);
}

/* ---- dispatch -------------------------------------------------------------- */

typedef struct {
    const char *name;
    int (*fn)(Shell *, const Command *);
} Builtin;

static const Builtin builtins[] = {
    {"cd", bi_cd},
    {"pwd", bi_pwd},
    {"exit", bi_exit},
    {"jobs", bi_jobs},
};

static const Builtin *lookup(const char *name)
{
    for (size_t i = 0; i < sizeof builtins / sizeof builtins[0]; i++) {
        if (strcmp(builtins[i].name, name) == 0)
            return &builtins[i];
    }
    return NULL;
}

bool builtin_is(const char *name)
{
    return name != NULL && lookup(name) != NULL;
}

int builtin_run(Shell *sh, const Command *cmd)
{
    const Builtin *b = lookup(cmd->argv[0]);

    return b->fn(sh, cmd);
}
