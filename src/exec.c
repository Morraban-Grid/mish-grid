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
#include "jobs.h"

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
        } else {
            /* The target was closed, so open() returned it directly. dup2(fd, fd) is a no-op
             * and would leave O_CLOEXEC set, silently closing the stream at exec. */
            fcntl(fd, F_SETFD, 0);
        }
    }
    return 0;
}

/* ---- builtin in the parent ------------------------------------------------- */

/*
 * A standard descriptor saved before a builtin's redirections. If it was closed
 * to begin with there is nothing to save, and restoring means closing it again;
 * otherwise a redirection would stay open as the shell's own stdin/stdout.
 */
typedef struct {
    int saved;     /* duplicate above the range commands use, or -1 */
    bool was_open;
} SavedFd;

static SavedFd save_fd(int fd)
{
    SavedFd s = {-1, fcntl(fd, F_GETFD) != -1};

    if (s.was_open)
        s.saved = fcntl(fd, F_DUPFD_CLOEXEC, 10);
    return s;
}

static bool save_ok(SavedFd s)
{
    return !s.was_open || s.saved >= 0;
}

static void restore_fd(SavedFd s, int fd)
{
    if (s.saved >= 0) {
        dup2(s.saved, fd);
        close(s.saved);
    } else if (!s.was_open) {
        close(fd);
    }
}

static int run_builtin_in_parent(Shell *sh, const Command *cmd)
{
    SavedFd saved_in = save_fd(STDIN_FILENO);
    SavedFd saved_out = save_fd(STDOUT_FILENO);
    int status;

    if (!save_ok(saved_in) || !save_ok(saved_out)) { /* e.g. EMFILE: cannot undo redirections */
        fprintf(stderr, "mish: cannot save the standard descriptors: %s\n", strerror(errno));
        if (saved_in.saved >= 0)
            close(saved_in.saved);
        if (saved_out.saved >= 0)
            close(saved_out.saved);
        return 1;
    }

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

/*
 * pipe() whose ends are both >= 3 and close-on-exec. With a standard descriptor
 * closed, plain pipe() would return 0/1/2 itself, and the later dup2(fd, fd) is
 * a no-op that leaves O_CLOEXEC set.
 */
static int make_pipe(int fds[2])
{
    if (pipe(fds) < 0)
        return -1;
    for (int i = 0; i < 2; i++) {
        if (fds[i] < 3) {
            int hi = fcntl(fds[i], F_DUPFD_CLOEXEC, 3);
            if (hi < 0) {
                int err = errno;
                close(fds[0]);
                close(fds[1]);
                errno = err;
                return -1;
            }
            close(fds[i]);
            fds[i] = hi;
        } else {
            fcntl(fds[i], F_SETFD, FD_CLOEXEC);
        }
    }
    return 0;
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
_Noreturn static void run_stage(Shell *sh, const Command *cmd, size_t idx, size_t n, int *pfd,
                                bool bg, pid_t pgid)
{
    reset_child_signals();
    if (bg)
        setpgid(0, pgid); /* pgid 0 = lead a new group; the parent does the same (race-free) */

    if (idx > 0 && dup2(pfd[2 * (idx - 1)], STDIN_FILENO) < 0) {
        fprintf(stderr, "mish: dup2: %s\n", strerror(errno));
        _exit(1);
    }
    if (idx + 1 < n && dup2(pfd[2 * idx + 1], STDOUT_FILENO) < 0) {
        fprintf(stderr, "mish: dup2: %s\n", strerror(errno));
        _exit(1);
    }
    close_pipes(pfd, n - 1); /* every copy: a lingering write end would block EOF forever */

    if (bg && idx == 0) { /* REQ-BG-04: a background job must not read the shell's input */
        int nul = open("/dev/null", O_RDONLY);
        if (nul >= 0 && nul != STDIN_FILENO) {
            dup2(nul, STDIN_FILENO);
            close(nul);
        }
    }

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

/*
 * Wait for one specific child, retrying on EINTR. Returns its shell status and
 * sets *got_sigint if it was killed by SIGINT.
 */
static int wait_for(pid_t pid, bool *got_sigint)
{
    int wstatus;

    while (waitpid(pid, &wstatus, 0) < 0) {
        if (errno != EINTR) {
            fprintf(stderr, "mish: waitpid: %s\n", strerror(errno));
            return 1;
        }
    }
    if (WIFSIGNALED(wstatus) && WTERMSIG(wstatus) == SIGINT)
        *got_sigint = true;
    return job_status_from_wait(wstatus);
}

/*
 * Run an N-stage pipeline (N >= 1). N-1 pipes are created before any fork; the
 * parent closes every one of them right after the last fork.
 *
 * Foreground: wait for all children (REQ-PIPE-03) and return the status of the
 * last stage (REQ-EXEC-04). Background: put the stages in one process group,
 * register the job, print "[id] pid" and return 0 without waiting.
 */
static int run_pipeline(Shell *sh, const Pipeline *pl, const char *line)
{
    size_t n = pl->ncmds;
    size_t npipes = n - 1;
    bool bg = pl->background;
    int *pfd = NULL;
    pid_t *pids = NULL;
    size_t forked = 0;
    int status = 1;
    bool interrupted = false;

    if (bg && jobs_full()) { /* REQ-JOB-02: refuse before forking anything */
        fprintf(stderr, "mish: too many background jobs\n");
        return 1;
    }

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
        if (make_pipe(&pfd[2 * i]) < 0) {
            fprintf(stderr, "mish: pipe: %s\n", strerror(errno));
            goto out;
        }
    }

    fflush(NULL); /* never let a forked child inherit unflushed output */
    for (; forked < n; forked++) {
        pid_t pid = fork();
        if (pid < 0) {
            fprintf(stderr, "mish: fork: %s\n", strerror(errno));
            break;
        }
        if (pid == 0)
            run_stage(sh, &pl->cmds[forked], forked, n, pfd, bg, forked == 0 ? 0 : pids[0]);
        pids[forked] = pid;
        if (bg)
            setpgid(pid, forked == 0 ? pid : pids[0]);
    }

    /* The parent must not keep any pipe end open, or readers never see EOF. */
    if (pfd != NULL)
        close_pipes(pfd, npipes);

    if (bg && forked == n) {
        int id = jobs_add(pids[n - 1], line);
        if (id >= 0) {
            fprintf(stderr, "[%d] %d\n", id, (int)pids[n - 1]); /* REQ-BG-01 */
            status = 0;
            goto done;
        }
        fprintf(stderr, "mish: cannot track the background job; waiting for it\n");
    }

    for (size_t i = 0; i < forked; i++) {
        int st = wait_for(pids[i], &interrupted);
        if (i + 1 == n)
            status = st;
    }
    if (interrupted && sh->interactive)
        fputc('\n', stderr); /* the terminal only echoed ^C; end that line like bash does */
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

void exec_pipeline(Shell *sh, const Pipeline *pl, const char *line)
{
    /* A lone foreground builtin runs in the parent (REQ-EXEC-05); everything else forks. */
    if (pl->ncmds == 1 && !pl->background && builtin_is(pl->cmds[0].argv[0]))
        sh->last_status = run_builtin_in_parent(sh, &pl->cmds[0]);
    else
        sh->last_status = run_pipeline(sh, pl, line);
}
