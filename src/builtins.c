#include "builtins.h"

#include "jobs.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern char **environ; /* POSIX does not declare it in any header */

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

/* True if s[0..len) is a valid variable name: [A-Za-z_][A-Za-z0-9_]* (and not empty). */
static bool is_identifier(const char *s, size_t len)
{
    if (len == 0 || !(isalpha((unsigned char)s[0]) || s[0] == '_'))
        return false;
    for (size_t i = 1; i < len; i++) {
        if (!(isalnum((unsigned char)s[i]) || s[i] == '_'))
            return false;
    }
    return true;
}

/* Order environment entries ("NAME=value") by NAME only, so that A0=... sorts after A=.... */
static int compare_env(const void *pa, const void *pb)
{
    const char *a = *(const char *const *)pa;
    const char *b = *(const char *const *)pb;
    size_t la = strcspn(a, "="), lb = strcspn(b, "=");
    int c = memcmp(a, b, la < lb ? la : lb);

    if (c != 0)
        return c;
    return la < lb ? -1 : la > lb;
}

/* `export` with no arguments: the environment, sorted by name, as NAME=value. */
static int print_environment(void)
{
    size_t n = 0;

    while (environ != NULL && environ[n] != NULL)
        n++;
    const char **sorted = malloc((n + 1) * sizeof *sorted);
    if (sorted == NULL) {
        fprintf(stderr, "mish: export: out of memory\n");
        return 1;
    }
    for (size_t i = 0; i < n; i++)
        sorted[i] = environ[i];
    qsort(sorted, n, sizeof *sorted, compare_env);
    for (size_t i = 0; i < n; i++)
        printf("%s\n", sorted[i]);
    free(sorted);
    return 0;
}

static int bi_export(Shell *sh, const Command *cmd)
{
    (void)sh;
    int status = 0;

    if (cmd->argc == 1)
        return print_environment();

    for (size_t i = 1; i < cmd->argc; i++) {
        const char *arg = cmd->argv[i];
        const char *eq = strchr(arg, '=');
        size_t len = eq != NULL ? (size_t)(eq - arg) : strlen(arg);

        if (!is_identifier(arg, len)) {
            fprintf(stderr, "mish: export: '%s': not a valid identifier\n", arg);
            status = 1;
            continue;
        }
        if (eq == NULL)
            continue; /* `export NAME`: there is no separate shell variable to promote */

        char *name = malloc(len + 1);
        if (name == NULL) {
            fprintf(stderr, "mish: export: out of memory\n");
            status = 1;
            continue;
        }
        memcpy(name, arg, len);
        name[len] = '\0';
        if (setenv(name, eq + 1, 1) != 0) {
            fprintf(stderr, "mish: export: %s: %s\n", name, strerror(errno));
            status = 1;
        }
        free(name);
    }
    return status;
}

static int bi_unset(Shell *sh, const Command *cmd)
{
    (void)sh;
    int status = 0;

    for (size_t i = 1; i < cmd->argc; i++) {
        const char *arg = cmd->argv[i];

        if (!is_identifier(arg, strlen(arg))) { /* a '=' is not an identifier character */
            fprintf(stderr, "mish: unset: '%s': not a valid identifier\n", arg);
            status = 1;
            continue;
        }
        unsetenv(arg);
    }
    return status;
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
    {"export", bi_export},
    {"unset", bi_unset},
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
