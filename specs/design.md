# mish-grid — Design and architecture

## 1. Data flow

```
line (char *)
   │
   ▼
[lexer]  ──►  Token[] (WORD, PIPE, REDIR_IN, REDIR_OUT, REDIR_APPEND, BG, EOF)
   │
   ▼
[parser] ──►  Pipeline { Command[] cmds, bool background }
   │
   ▼
[exec]   ──►  builtins in parent process  |  fork() + dup2() + pipe() + execvp()
   │
   ▼
[jobs/signals] ──► fixed job table + sigaction(SIGINT, SIGCHLD)
```

A unidirectional four-stage pipeline. Each stage returns an explicit error code; none prints directly except `main` and `exec` (messages to stderr).

## 2. Repository layout

```
mish-grid/
├── src/        main.c lexer.c parser.c exec.c builtins.c signals.c jobs.c
├── include/    lexer.h parser.h exec.h builtins.h signals.h jobs.h
├── tests/      run_tests.sh, unit/ (lexer and parser), cases/ (per REQ-*)
├── specs/      requirements.md design.md tasks.md
├── Makefile    targets: all, san, test, test-san, unit, clean
└── README.md
```

## 3. Modules

| Module | Responsibility | Covers |
|---|---|---|
| `main.c` | Installs signals, picks mode (REPL / stdin / `-c`), `getline` loop, drains job events before each prompt. | REQ-MODE |
| `lexer.c` | Line → `Token[]`. State machine: normal, single quote, double quote, escape. | REQ-LEX |
| `parser.c` | `Token[]` → `Pipeline`. Validates the grammar and reports errors. | REQ-PARSE |
| `exec.c` | Pipes, forks, redirections, waiting, exit status. | REQ-EXEC/PIPE/REDIR |
| `builtins.c` | `cd pwd exit jobs export unset`. | REQ-BI |
| `signals.c` | `sigaction` for SIGINT/SIGCHLD; the two flags and their atomic read-and-clear. | REQ-SIG |
| `jobs.c` | Bounded table of background jobs: add, reap, list, notices. | REQ-BG/JOB |

## 4. Data structures

```c
typedef enum { TOK_WORD, TOK_PIPE, TOK_REDIR_IN, TOK_REDIR_OUT,
               TOK_REDIR_APPEND, TOK_BG, TOK_EOF } TokenKind;

typedef struct { TokenKind kind; char *text; /* WORD only, heap */ } Token;

typedef enum { REDIR_IN, REDIR_OUT, REDIR_APPEND } RedirKind;
typedef struct { RedirKind kind; char *path; } Redir;

typedef struct {
    char  **argv;     /* NULL-terminated for execvp */
    size_t  argc;
    Redir  *redirs;
    size_t  nredirs;
} Command;

typedef struct {
    Command *cmds;
    size_t   ncmds;
    bool     background;
} Pipeline;

typedef enum { JOB_FREE, JOB_RUNNING, JOB_DONE } JobState;
typedef struct { pid_t pid; int id; JobState state; int status; char *cmdline; } Job;
#define MAX_JOBS 64
```

### Memory ownership
- `lexer_run` returns a `Token[]` whose `text` fields are owned by the array; `tokens_free` releases them.
- `parser_run` **copies** (`strdup`) words into the `Pipeline`, so a `Pipeline` owns its memory and can be freed independently of the tokens.
- All structures live for one REPL iteration and are released by `pipeline_free(&pl)` / `tokens_free()` through a single exit point (`goto cleanup`) per iteration, including error paths.
- `jobs` keeps its own copy of `cmdline`, freed when the job is retired.

## 5. Key design decisions

### 5.1 Pipes and descriptors
For N commands, N−1 pipes `[r, w]` are created **before** forking. Each child `dup2`s its read end (if i>0) and write end (if i<N−1) and then closes **all** original pipe fds. The parent also closes all of them after the last fork. A write end left open in the parent would prevent EOF in `cat`/`grep` and hang the shell. Pipe ends are also marked `FD_CLOEXEC`, so an `exec`'d stage can never inherit a stray end even if a close were missed. Verification (NFR-FD-01): `ls /proc/self/fd` inside a stage and after 300 consecutive pipelines must show only 0, 1, 2 (+ ls's own directory handle). The suite runs every case under a timeout, so a leaked write end shows up as a failure instead of a hung run.

### 5.2 Redirection order
Pipes are wired first; redirections are then applied left to right with `open` + `dup2`. So `cmd > a > b` creates and truncates `a`, and stdout ends up on `b`, as in POSIX. A failing `open` in a child calls `_exit(1)` after writing the error; for a builtin in the parent, the saved fds (`dup`) are restored.

### 5.3 Builtin in parent vs child
A single-command pipeline that is a builtin runs in the parent (required by `cd`, `exit`, `export`), saving and restoring stdin/stdout around its redirections. Inside a pipeline every command (even builtins) runs in a child, so `cd /tmp | cat` does not change the parent's directory.

### 5.4 Signals and async-signal-safety
- **Handlers only set flags** (`volatile sig_atomic_t`): `child_exited` (SIGCHLD) and `sigint_received` (SIGINT). They never call stdio, `malloc` or touch the job table (NFR-SIG-01). Reading a flag blocks both signals around the read-and-clear so none is lost.
- **Reaping** happens in the main loop only: `jobs_reap()` calls `waitpid(-1, WNOHANG)` until it returns 0, marks known jobs done and silently reaps unknown children (earlier stages of a background pipeline). Notices (`Done`/`Exit N`) are printed there, never in a handler. Foreground pipelines wait on their own PIDs with `waitpid(pid)`, so generic reaping can never steal them: it only runs between commands.
- **Interactive mode** (stdin is a TTY): SIGINT and SIGCHLD are blocked while the loop inspects the flags, then `pselect(stdin, mask = old)` waits for input with the signals atomically unblocked. A signal makes `pselect` return `EINTR`, the loop sees the flag, prints the notice/newline, reprints the prompt and waits again. There is no window between "check flags" and "block in read", and no input is consumed by an interrupted `getline`. SIGINT is installed without `SA_RESTART`.
- **Script/`-c` mode**: only SIGCHLD is handled, with `SA_RESTART`, so an interrupted `read` on a pipe is transparently resumed (an interrupted `getline` could otherwise drop a partial line). Flags are checked before each `getline`. SIGINT keeps its default action.
- A SIGINT that arrives while a command runs is consumed by that command: the child dies with status 130 (mish prints a newline, as the terminal only echoed `^C`), and the flag is cleared after the command.
- Children restore `SIG_DFL` for SIGINT/SIGCHLD and an empty signal mask before `execvp` (REQ-SIG-03).

### 5.5 Background jobs
Fixed table of 64 entries; slot `i` is job id `i + 1`, so the id is always the smallest free one. A job is identified by the PID of the last process of its pipeline. Before forking, a full table rejects the command (REQ-JOB-02). Every stage of a background pipeline joins one process group (`setpgid`, called in both parent and child to avoid a race), so the terminal's SIGINT, which goes to the foreground group, never reaches it (REQ-BG-02). The first stage reads `/dev/null` unless it has an explicit `<` (REQ-BG-04). The launch prints `[id] pid` and returns status 0 without waiting. When reaped, a job becomes `DONE`; the next notice pass prints it and frees the slot. The job's command line is the input line with surrounding whitespace and one trailing `&` removed.

### 5.6 Environment builtins
`export` and `unset` operate directly on the process environment (`setenv` / `unsetenv`): mish has no shell variables separate from it, so every child simply inherits what they set. `NAME` is validated against `[A-Za-z_][A-Za-z0-9_]*` and every argument is processed even when an earlier one is invalid (status 1 at the end). `export` alone prints `environ` sorted by name (compared up to the `=`, so `A=` sorts before `A0=`). Because they are ordinary builtins they follow the parent/child rule of 5.3: only a lone foreground command changes the shell.

### 5.7 Exit statuses
| Situation | Status |
|---|---|
| Success | 0 |
| Redirection failure / builtin failure | 1 |
| Syntax error / invalid `exit` usage | 2 |
| Not executable | 126 |
| Not found | 127 |
| Killed by signal N | 128 + N |

### 5.8 Errors
Functions return `int` (0 = ok, negative = error) or `NULL`; messages go to stderr prefixed with `mish: `. `perror` is used only right after the failing syscall.

## 6. Testing strategy
- **Unit** (`tests/unit/`): lexer and parser, compiled together with the module under test; no fork.
- **Integration** (`tests/run_tests.sh`): feeds `./mish` through stdin or `-c` and compares stdout, stderr and `$?`. Each case is named with its `REQ-*`.
- **Sanitizers**: `make test-san` builds with ASan/UBSan and runs the whole suite against that binary.
- **Descriptors**: a test runs a pipeline and then lists `/proc/self/fd` inside mish to check for leaks.
- **Zombies**: launches `sleep 0.2 &`, waits, and checks with `ps` that no process is in state Z.

## 7. Build
`CFLAGS = -std=c11 -Wall -Wextra -Werror -pedantic -D_POSIX_C_SOURCE=200809L`; `make san` builds `./mish-san` adding `-fsanitize=address,undefined -g -O0`.

## 8. Signal-safety audit (NFR-SIG-01, T-072)

Audited at v0.1.0 and enforced since by `tests/check_signal_safety.sh` (part of `make test`):

| Check | Result |
|---|---|
| Handlers installed | Exactly two, via `sigaction`: `on_sigint` (interactive mode only) and `on_sigchld`. `signal()` is never used. |
| Handler bodies | One store of `1` into a `static volatile sig_atomic_t`. No function calls (so no stdio, `malloc`/`free`, job-table access or list manipulation), and no `errno` change to preserve. |
| Flag consumers | `signals_take_*` read-and-clear with SIGINT/SIGCHLD blocked, so a signal landing between the read and the clear is not lost. |
| Where the real work happens | `jobs_reap`, `jobs_report_done`, prompt redraws: all in the main loop, never reachable from a handler. |
| Blocking read on a terminal | `pselect` with the old mask: atomic unblock-and-wait; no check-then-block race. |
| Foreground waiting | `waitpid(pid)` on specific PIDs, retried on `EINTR`; the generic `waitpid(-1)` only runs between commands. |
| Post-`fork`, pre-`exec` child code | Uses `fprintf`/`strerror`, which are not async-signal-safe in general. This is acceptable only because mish is single-threaded and the child resets its handlers to `SIG_DFL` (and clears the mask) first: the one handler that could run in that tiny window just sets a flag. |

Known cosmetic limitation: when a job notice interrupts an idle prompt, the screen is redrawn without the half-typed text, which stays in the terminal's input buffer.

## 9. Robustness findings from milestone 7

Edge-case tests (`tests/cases/70_edge_cases.sh`) exposed a real bug class and its fix: when stdin or stdout is **closed** at start-up, `open()` and `pipe()` return descriptor 0/1 themselves, so `dup2(fd, fd)` is a no-op that leaves `O_CLOEXEC` set and the command silently loses that stream. Fixes: pipe ends are moved to descriptors ≥ 3; an `open()` that lands exactly on its target clears `FD_CLOEXEC`; a builtin redirected in the parent remembers whether the standard descriptor was open and closes it again afterwards instead of leaving the redirection target in its place.

