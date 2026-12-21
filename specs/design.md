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
| `signals.c` | `sigaction` for SIGINT/SIGCHLD; queue of reaped PIDs. | REQ-SIG |
| `jobs.c` | Bounded table of background jobs. | REQ-BG/JOB |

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
- **SIGCHLD**: the handler only sets `child_exited = 1` (`volatile sig_atomic_t`). In the main loop, before each prompt, if the flag is set children are reaped with `waitpid(-1, &st, WNOHANG)` in a loop and `jobs` is updated; `[id] Done` messages are printed there, never in the handler. Installed with `SA_RESTART | SA_NOCLDSTOP`.
- **SIGINT**: the handler only sets `sigint_received = 1` (without `SA_RESTART`, so `getline` returns `EINTR`). The REPL discards the partial line, prints `\n` and reprints the prompt. While waiting for a foreground child, mish stays alive and the child (with `SIG_DFL`) dies from the signal → status 130.
- Children restore `SIG_DFL` and unblock signals before `execvp`.
- To avoid a race between generic reaping and foreground waiting, a foreground pipeline waits with `waitpid(pid, …)` on specific PIDs; generic `waitpid(-1)` reaping happens only in the main loop and only accounts for background jobs.

### 5.5 Background jobs
Fixed table of 64 entries. `id` is the smallest free integer ≥ 1. A job is identified by the PID of the last process of the pipeline; the other PIDs of the pipeline are still reaped but not tracked. Background jobs are shielded from terminal SIGINT (REQ-BG-02) with `setpgid(0,0)` in the child, so the terminal's SIGINT reaches only the foreground group.

### 5.6 Exit statuses
| Situation | Status |
|---|---|
| Success | 0 |
| Redirection failure / builtin failure | 1 |
| Syntax error / invalid `exit` usage | 2 |
| Not executable | 126 |
| Not found | 127 |
| Killed by signal N | 128 + N |

### 5.7 Errors
Functions return `int` (0 = ok, negative = error) or `NULL`; messages go to stderr prefixed with `mish: `. `perror` is used only right after the failing syscall.

## 6. Testing strategy
- **Unit** (`tests/unit/`): lexer and parser, compiled together with the module under test; no fork.
- **Integration** (`tests/run_tests.sh`): feeds `./mish` through stdin or `-c` and compares stdout, stderr and `$?`. Each case is named with its `REQ-*`.
- **Sanitizers**: `make test-san` builds with ASan/UBSan and runs the whole suite against that binary.
- **Descriptors**: a test runs a pipeline and then lists `/proc/self/fd` inside mish to check for leaks.
- **Zombies**: launches `sleep 0.2 &`, waits, and checks with `ps` that no process is in state Z.

## 7. Build
`CFLAGS = -std=c11 -Wall -Wextra -Werror -pedantic -D_POSIX_C_SOURCE=200809L`; `make san` builds `./mish-san` adding `-fsanitize=address,undefined -g -O0`.
