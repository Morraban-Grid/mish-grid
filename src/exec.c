#include "exec.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "builtins.h"

/* ---- redirections ---------------------------------------------------------- */

/*
 * Apply the command's redirections left to right (REQ-REDIR-03).
 * Returns 0, or -1 after printing a message when an open() fails (REQ-REDIR-01).
 */
static int apply_redirs(const Command *cmd)
{
    for (size_t i = 0; i < cmd->nredirs; i++) {
        const Redir *r = &cmd->redirs[i];
        int flags;
        int target;

        switch (r->kind) {
        case REDIR_IN:
            flags = O_RDONLY;
            target = STDIN_FILENO;
            break;
        case REDIR_OUT:
            flags = O_WRONLY | O_CREAT | O_TRUNC;
            target = STDOUT_FILENO;
            break;
        default: /* REDIR_APPEND */
            flags = O_WRONLY | O_CREAT | O_APPEND;
            target = STDOUT_FILENO;
            break;
        }

        /* 0666 is filtered by the umask (REQ-REDIR-04). */
        int fd = open(r->path, flags | O_CLOEXEC, 0666);
        if (fd < 0) {
            fprintf(stderr, "mish: %s: %s\n", r->path, strerror(errno));
            return -1;
        }
        if (fd != target) {
            if (dup2(fd, target) < 0) {
                fprintf(stderr, "mish: dup2: %s\n", strerror(errno));
                close(fd);
                return -1;
            }
            close(fd);
        }
    }
    return 0;
}

/* ---- builtin in the parent ------------------------------------------------- */

/* Duplicate fd above the range commands use, so it never collides with 0/1/2. */
static int save_fd(int fd)
{
    return fcntl(fd, F_DUPFD_CLOEXEC, 10);
}

static void restore_fd(int saved, int fd)
{
    if (saved >= 0) {
        dup2(saved, fd);
        close(saved);
    }
}

static int run_builtin_in_parent(Shell *sh, const Command *cmd)
{
    int saved_in = save_fd(STDIN_FILENO);
    int saved_out = save_fd(STDOUT_FILENO);
    int status;

    fflush(stdout);
    if (apply_redirs(cmd) != 0) {
        status = 1;
    } else {
        status = builtin_run(sh, cmd);
        fflush(stdout); /* flush while stdout still points at the redirection target */
    }
    restore_fd(saved_in, STDIN_FILENO);
    restore_fd(saved_out, STDOUT_FILENO);
    return status;
}

/* ---- pipeline stages ------------------------------------------------------- */

static void reset_child_signals(void)
{
    struct sigaction sa;
    sigset_t none;

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);   /* REQ-SIG-03 */
    sigaction(SIGCHLD, &sa, NULL);
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);
}

static void close_pipes(int *pfd, size_t npipes)
{
    for (size_t i = 0; i < 2 * npipes; i++) {
        if (pfd[i] >= 0) {
            close(pfd[i]);
            pfd[i] = -1;
        }
    }
}

/*
 * Body of the child that runs stage `idx` of `n`. Never returns.
 *
 * Order matters (REQ-REDIR-03): connect the pipes first, close every original
 * pipe descriptor, and only then apply the stage's own redirections, so that an
 * explicit `>` or `<` overrides the pipe.
 */
_Noreturn static void run_stage(Shell *sh, const Command *cmd, size_t idx, size_t n, int *pfd)
{
    reset_child_signals();

    if (idx > 0 && dup2(pfd[2 * (idx - 1)], STDIN_FILENO) < 0) {
        fprintf(stderr, "mish: dup2: %s\n", strerror(errno));
        _exit(1);
    }
    if (idx + 1 < n && dup2(pfd[2 * idx + 1], STDOUT_FILENO) < 0) {
        fprintf(stderr, "mish: dup2: %s\n", strerror(errno));
        _exit(1);
    }
    close_pipes(pfd, n - 1); /* every copy: a lingering write end would block EOF forever */

    if (apply_redirs(cmd) != 0)
        _exit(1);

    if (builtin_is(cmd->argv[0])) { /* REQ-EXEC-05: builtins in a pipeline run in a child */
        int status = builtin_run(sh, cmd);
        fflush(stdout);
        _exit(status);
    }

    execvp(cmd->argv[0], cmd->argv);

    /* execvp only returns on failure. */
    int err = errno;
    if (err == ENOENT) {
        if (strchr(cmd->argv[0], '/') != NULL)
            fprintf(stderr, "mish: %s: %s\n", cmd->argv[0], strerror(err));
        else
            fprintf(stderr, "mish: %s: command not found\n", cmd->argv[0]);
        _exit(127); /* REQ-EXEC-02 */
    }
    fprintf(stderr, "mish: %s: %s\n", cmd->argv[0], strerror(err));
    _exit(126); /* REQ-EXEC-03 */
}

/* Translate a wait status into a shell exit status (REQ-SIG-04). */
static int status_from_wait(int wstatus)
{
    if (WIFEXITED(wstatus))
        return WEXITSTATUS(wstatus);
    if (WIFSIGNALED(wstatus))
        return 128 + WTERMSIG(wstatus);
    return 1;
}

/* Wait for one specific child, retrying on EINTR. Returns its shell status. */
static int wait_for(pid_t pid)
{
    int wstatus;

    while (waitpid(pid, &wstatus, 0) < 0) {
        if (errno != EINTR) {
            fprintf(stderr, "mish: waitpid: %s\n", strerror(errno));
            return 1;
        }
    }
    return status_from_wait(wstatus);
}

/*
 * Run an N-stage foreground pipeline (N >= 1) and return the status of the last
 * stage (REQ-EXEC-04). N-1 pipes are created before any fork; the parent closes
 * every one of them right after the last fork and then waits for all children
 * (REQ-PIPE-03).
 */
static int run_pipeline(Shell *sh, const Pipeline *pl)
{
    size_t n = pl->ncmds;
    size_t npipes = n - 1;
    int *pfd = NULL;
    pid_t *pids = NULL;
    size_t forked = 0;
    int status = 1;

    pids = calloc(n, sizeof *pids);
    if (npipes > 0)
        pfd = malloc(2 * npipes * sizeof *pfd);
    if (pids == NULL || (npipes > 0 && pfd == NULL)) {
        fprintf(stderr, "mish: out of memory\n");
        goto out;
    }
    for (size_t i = 0; i < 2 * npipes; i++)
        pfd[i] = -1;

    for (size_t i = 0; i < npipes; i++) {
        if (pipe(&pfd[2 * i]) < 0) {
            fprintf(stderr, "mish: pipe: %s\n", strerror(errno));
            goto out;
        }
        fcntl(pfd[2 * i], F_SETFD, FD_CLOEXEC);
        fcntl(pfd[2 * i + 1], F_SETFD, FD_CLOEXEC);
    }

    fflush(NULL); /* never let a forked child inherit unflushed output */
    for (; forked < n; forked++) {
        pid_t pid = fork();
        if (pid < 0) {
            fprintf(stderr, "mish: fork: %s\n", strerror(errno));
            break;
        }
        if (pid == 0)
            run_stage(sh, &pl->cmds[forked], forked, n, pfd);
        pids[forked] = pid;
    }

    /* The parent must not keep any pipe end open, or readers never see EOF. */
    if (pfd != NULL)
        close_pipes(pfd, npipes);

    for (size_t i = 0; i < forked; i++) {
        int st = wait_for(pids[i]);
        if (i + 1 == n)
            status = st;
    }
    goto done;

out:
    if (pfd != NULL)
        close_pipes(pfd, npipes);
done:
    free(pfd);
    free(pids);
    return status; /* 1 unless the last stage was forked and reaped */
}

/* ---- entry point ----------------------------------------------------------- */

void exec_pipeline(Shell *sh, const Pipeline *pl)
{
    if (pl->background) {
        fprintf(stderr, "mish: background jobs are not implemented yet\n");
        sh->last_status = 1;
        return;
    }

    /* A lone builtin runs in the parent (REQ-EXEC-05); everything else forks. */
    if (pl->ncmds == 1 && builtin_is(pl->cmds[0].argv[0]))
        sh->last_status = run_builtin_in_parent(sh, &pl->cmds[0]);
    else
        sh->last_status = run_pipeline(sh, pl);
}
