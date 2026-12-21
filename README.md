# mish-grid

`mish` is a small interactive and non-interactive command interpreter written in C11 on top of POSIX system calls (`fork`, `execvp`, `pipe`, `dup2`, `waitpid`, `sigaction`). It is a portfolio project that demonstrates process lifecycle management, file descriptor hygiene, asynchronous signal handling and leak-free memory management. It does not aim to replace bash or zsh.

**Status:** milestones 1–5 done (lexer, parser, execution, builtins, redirections, pipelines, signals, background jobs). Remaining: edge cases, README polish and screenshots (milestone 7). Edge cases and documentation are next; see [`specs/tasks.md`](specs/tasks.md).

## Approach: Spec-Driven Development

Behavior is designed before it is coded. Every requirement has a stable ID that maps 1:1 to an executable test.

| Document | Purpose |
|---|---|
| [`specs/requirements.md`](specs/requirements.md) | Functional and non-functional requirements (`REQ-*`, `NFR-*`) |
| [`specs/design.md`](specs/design.md) | Architecture, data structures and key design decisions |
| [`specs/tasks.md`](specs/tasks.md) | Milestones and tasks, with the implementation loop |

## Architecture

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

## Build and test

```sh
make            # build ./mish
make san        # build ./mish-san with AddressSanitizer + UndefinedBehaviorSanitizer
make unit       # run unit tests (lexer, parser)
make test       # acceptance suite against ./mish
make test-san   # acceptance suite against ./mish-san
make clean
```

Compiler flags: `-std=c11 -Wall -Wextra -Werror -pedantic`.

## Requirement traceability

Filled in as each milestone lands.

| Requirement | Test | Status |
|---|---|---|
| REQ-LEX-01 | `tests/unit/test_lexer.c` | passing |
| REQ-LEX-02 | `tests/unit/test_lexer.c` | passing |
| REQ-LEX-03 | `tests/unit/test_lexer.c` | passing |
| REQ-LEX-04 | `tests/unit/test_lexer.c` | passing |
| REQ-LEX-05 | `tests/unit/test_lexer.c` | passing |
| REQ-LEX-06 | `tests/unit/test_lexer.c` | passing |
| REQ-LEX-07 | `tests/unit/test_lexer.c` | passing |
| REQ-LEX-08 | `tests/unit/test_lexer.c` | passing |
| REQ-PARSE-01 | `tests/unit/test_parser.c` | passing |
| REQ-PARSE-02 | `tests/unit/test_parser.c` | passing |
| REQ-PARSE-03 | `tests/unit/test_parser.c` | passing |
| REQ-PARSE-04 | `tests/unit/test_parser.c` | passing |
| NFR-MEM-02 | `tests/unit/test_parser.c` (`pipeline_free` safety) | passing |
| REQ-MODE-01…04 | `tests/cases/10_modes.sh` | passing |
| REQ-LEX-02, REQ-PARSE-01 (end to end) | `tests/cases/10_modes.sh` | passing |
| REQ-EXEC-01…05, REQ-SIG-04 | `tests/cases/20_exec.sh` | passing |
| REQ-BI-01…04, REQ-BI-07 | `tests/cases/30_builtins.sh` | passing |
| REQ-REDIR-01…04 | `tests/cases/40_redirections.sh` | passing |
| REQ-PIPE-01…03 | `tests/cases/50_pipelines.sh` | passing |
| REQ-EXEC-04/05 (pipelines), REQ-SIG-04 (last stage) | `tests/cases/50_pipelines.sh` | passing |
| REQ-REDIR-01…03 (combined with pipes) | `tests/cases/50_pipelines.sh` | passing |
| NFR-FD-01 | `tests/cases/40_redirections.sh`, `tests/cases/50_pipelines.sh` | passing |
| REQ-BG-01…04, REQ-JOB-01/02, REQ-BI-05 | `tests/cases/60_jobs_signals.sh`, `tests/unit/test_jobs.c` | passing |
| REQ-SIG-01…03 | `tests/cases/60_jobs_signals.sh` (real pseudo-terminal), `tests/unit/test_signals.c` | passing |
| REQ-SIG-02 (reaping, no zombies) | `tests/cases/50_pipelines.sh`, `tests/cases/60_jobs_signals.sh`, `tests/unit/test_jobs.c` | passing |

## Out of scope

Glob expansion (`*.c`), arithmetic `$(())`, variable expansion `$VAR`, command substitution, shell functions, history/readline, full terminal process-group control (`tcsetpgrp`), `;`, `&&`, `||` and here-documents.
