#include "exec.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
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

/* ---- external command in a child ------------------------------------------- */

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

_Noreturn static void child_exec(const Command *cmd)
{
    reset_child_signals();
    if (apply_redirs(cmd) != 0)
        _exit(1);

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

static int run_external(const Command *cmd)
{
    int wstatus;
    pid_t pid;

    fflush(NULL); /* never let a forked child inherit unflushed output */
    pid = fork();
    if (pid < 0) {
        fprintf(stderr, "mish: fork: %s\n", strerror(errno));
        return 1;
    }
    if (pid == 0)
        child_exec(cmd);

    while (waitpid(pid, &wstatus, 0) < 0) {
        if (errno != EINTR) {
            fprintf(stderr, "mish: waitpid: %s\n", strerror(errno));
            return 1;
        }
    }
    return status_from_wait(wstatus);
}

/* ---- entry point ----------------------------------------------------------- */

void exec_pipeline(Shell *sh, const Pipeline *pl)
{
    if (pl->ncmds > 1) {
        fprintf(stderr, "mish: pipelines are not implemented yet\n");
        sh->last_status = 1;
        return;
    }
    if (pl->background) {
        fprintf(stderr, "mish: background jobs are not implemented yet\n");
        sh->last_status = 1;
        return;
    }

    const Command *cmd = &pl->cmds[0];

    if (builtin_is(cmd->argv[0]))
        sh->last_status = run_builtin_in_parent(sh, cmd); /* REQ-EXEC-05 */
    else
        sh->last_status = run_external(cmd);
}
