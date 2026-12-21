# mish-grid

`mish` is a small interactive and non-interactive command interpreter written in **C11** on top of POSIX system calls (`fork`, `execvp`, `pipe`, `dup2`, `waitpid`, `sigaction`, `pselect`). It is a portfolio project that demonstrates process lifecycle management, file-descriptor hygiene, asynchronous signal handling and leak-free memory management. It does not aim to replace bash or zsh.

**Status:** every planned milestone is done. The `v0.1.0` tag predates the optional `export`/`unset` milestone, which is on `main`.

It was built with **Spec-Driven Development**: requirements, design and tasks were written first, every requirement has a stable ID, and every ID maps to an automated test (the table at the end of this page is generated from the tests and checked in CI-style by `make test`).

## Screenshots

All screenshots are **real sessions** of the `mish` binary, captured through a pseudo-terminal. The raw transcripts live in [`docs/screenshots/transcripts/`](docs/screenshots/transcripts) and `docs/screenshots/make_screenshots.sh` regenerates the images.

**Commands, builtins, redirections and syntax errors**

![Basic usage](docs/img/basics.png)

**Pipelines** — `ls /proc/self/fd | cat` shows that only descriptors 0–3 exist in a stage (no leaked pipe ends); `yes | head` ends thanks to SIGPIPE; a bad pipeline is rejected before anything runs.

![Pipelines](docs/img/pipelines.png)

**Background jobs** — `[id] pid` on launch, `jobs`, and a `Done` notice that appears at an idle prompt without pressing Enter.

![Background jobs](docs/img/jobs.png)

**Ctrl+C** — kills the foreground command, discards a half-typed line, never touches background jobs, and mish keeps running.

![Ctrl+C](docs/img/signals.png)

**Environment** — `export` / `unset` change what the commands mish runs can see; an invalid name is reported and the rest of the arguments still apply.

![Environment](docs/img/environment.png)

**Test suite** under AddressSanitizer + UndefinedBehaviorSanitizer.

![Test suite](docs/img/tests.png)

## Features

- **Three modes:** interactive REPL (`mish> `), commands read from stdin (scripts, pipes), and `mish -c "command"`.
- **External commands** resolved through `PATH` with `execvp`; pipelines of any length: `cmd1 | cmd2 | cmd3`.
- **Redirections:** `< file`, `> file` (truncate), `>> file` (append), applied left to right after the pipes are wired (`cmd > a > b` creates `a` and writes to `b`, as in POSIX).
- **Quoting:** `'single'`, `"double"`, `\` escapes, and operators glued to words (`ls|grep foo>out.txt`).
- **Background jobs:** `cmd &`, a bounded table of 64 jobs, the `jobs` builtin, and `Done` / `Exit N` notices.
- **Signals:** Ctrl+C interrupts the foreground command (status 130) without closing mish; finished children are reaped without leaving zombies.
- **Builtins:** `cd` (also `cd` alone → `$HOME`, updates `PWD`/`OLDPWD`), `pwd`, `exit [code]`, `jobs`, `export [NAME=value ...]`, `unset NAME ...`.
- **Clear errors:** syntax errors give status 2 and execute nothing; a failing redirection only fails its own command.

## Build and run

Requirements: a C11 compiler (tested with gcc), `make`, and — for the test suite — `bash` and GNU coreutils. The interactive tests additionally use `script` from util-linux and are skipped if it is missing.

```sh
make            # build ./mish
./mish          # interactive
./mish -c 'printf "a\nb\nc\n" | grep b | wc -l'
printf 'pwd\nls | wc -l\n' | ./mish      # script on stdin
```

```sh
make san        # ./mish-san with AddressSanitizer + UndefinedBehaviorSanitizer
make unit       # unit tests: lexer, parser, job table, signal flags (built with the sanitizers)
make test       # unit + traceability + signal-safety audit + acceptance suite on ./mish
make test-san   # the same, with the acceptance suite running ./mish-san
make clean
```

Compiler flags: `-std=c11 -Wall -Wextra -Werror -pedantic`.

### Exit statuses

| Situation | Status |
|---|---|
| Success | 0 |
| Redirection failure, builtin failure, job table full | 1 |
| Syntax error, `exit` with a non-numeric argument | 2 |
| Found but not executable | 126 |
| Command not found | 127 |
| Terminated by signal *N* (Ctrl+C is 2) | 128 + *N* (130) |

The status of a pipeline is the status of its last command; a background launch has status 0.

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

| Module | Responsibility |
|---|---|
| `src/main.c` | Mode selection, REPL (`getline`, or `pselect` on a terminal), one lex → parse → execute pass per line |
| `src/lexer.c` | State machine: line → tokens; quotes, escapes, glued operators |
| `src/parser.c` | Tokens → `Pipeline`; syntax errors; owns copies of every string |
| `src/exec.c` | Pipes, forks, redirections, waiting, builtins in the parent or in a child |
| `src/builtins.c` | `cd`, `pwd`, `exit`, `jobs`, `export`, `unset` |
| `src/jobs.c` | Bounded job table, non-blocking reaping, notices |
| `src/signals.c` | Handlers that only set `volatile sig_atomic_t` flags |

### Design decisions worth a look

- **Strict descriptor hygiene.** For *N* commands, *N*−1 pipes are created before forking. Every child closes every original pipe end and so does the parent; a write end left open in the parent would hang `cat`/`grep` forever. Pipe ends are also close-on-exec and kept at descriptors ≥ 3, so a closed stdin/stdout cannot make `dup2(fd, fd)` silently keep the wrong flags.
- **Redirections after pipes.** An explicit `>` or `<` overrides the pipe, and redirections are applied in source order.
- **Builtin where it belongs.** A lone builtin runs in the shell (so `cd` and `exit` work); inside a pipeline it runs in a child (`cd /tmp | cat` does not move the shell). Redirected builtins save and restore stdin/stdout.
- **Async-signal-safe handlers.** The handlers do a single store to a `volatile sig_atomic_t`. Reaping (`waitpid(-1, WNOHANG)`) and every message happen in the main loop, and foreground pipelines wait on their own PIDs so generic reaping can never steal them. `tests/check_signal_safety.sh` enforces this statically.
- **No lost signals at the prompt.** On a terminal, the loop blocks SIGINT/SIGCHLD while it inspects the flags and then waits with `pselect(…, &oldmask)`, which unblocks them atomically. Ctrl+C and `Done` notices therefore cannot slip between "check" and "block".
- **Memory ownership per line.** Tokens and the `Pipeline` live for one REPL iteration and are released on every path, including errors; the parser copies what it needs so the tokens can be freed first.
- **Background jobs** run in their own process group (so the terminal's Ctrl+C does not reach them) with stdin from `/dev/null` (so `cat &` cannot eat the script).

Details and rationale: [`specs/design.md`](specs/design.md).

## Testing

| Layer | Where | What |
|---|---|---|
| Unit | `tests/unit/` | lexer, parser, job table, signal flags, environment builtins — compiled with ASan + UBSan |
| Acceptance | `tests/cases/` | the real binary fed through stdin / `-c` / a pseudo-terminal; compares stdout, stderr and the exit status |
| Edge cases | `tests/cases/70_edge_cases.sh` | 1 MB words, 100-stage pipelines, closed standard descriptors, descriptor exhaustion, a deterministic fuzz run |
| Static checks | `tests/check_traceability.sh`, `tests/check_signal_safety.sh` | spec ↔ tests ↔ README consistency, handler audit |

The suite has 228 acceptance cases and 122 unit checks, all green with and without the sanitizers.

Every acceptance case runs under a timeout (a hung pipe fails the case instead of blocking the suite), and under the sanitizer build any ASan/UBSan/LeakSanitizer report fails the case, whatever else it checks. `valgrind` was not available in the development environment, so memory checking relies on the sanitizers.

### Requirement traceability

Generated by `tests/check_traceability.sh --update-readme` from the test sources; `make test` fails if this table is stale, if a requirement has no test, or if a test uses an unknown ID.

<!-- TRACE:BEGIN (generated by tests/check_traceability.sh) -->
| Requirement | Verified by |
|---|---|
| REQ-MODE-01 | `tests/cases/10_modes.sh` |
| REQ-MODE-02 | `tests/cases/10_modes.sh` |
| REQ-MODE-03 | `tests/cases/10_modes.sh` |
| REQ-MODE-04 | `tests/cases/10_modes.sh` |
| REQ-LEX-01 | `tests/cases/70_edge_cases.sh`, `tests/unit/test_lexer.c` |
| REQ-LEX-02 | `tests/cases/10_modes.sh`, `tests/cases/70_edge_cases.sh`, `tests/unit/test_lexer.c` |
| REQ-LEX-03 | `tests/unit/test_lexer.c` |
| REQ-LEX-04 | `tests/unit/test_lexer.c` |
| REQ-LEX-05 | `tests/unit/test_lexer.c` |
| REQ-LEX-06 | `tests/unit/test_lexer.c` |
| REQ-LEX-07 | `tests/cases/70_edge_cases.sh`, `tests/unit/test_lexer.c` |
| REQ-LEX-08 | `tests/unit/test_lexer.c` |
| REQ-PARSE-01 | `tests/cases/10_modes.sh`, `tests/cases/50_pipelines.sh`, `tests/unit/test_parser.c` |
| REQ-PARSE-02 | `tests/unit/test_parser.c` |
| REQ-PARSE-03 | `tests/cases/70_edge_cases.sh`, `tests/unit/test_parser.c` |
| REQ-PARSE-04 | `tests/unit/test_parser.c` |
| REQ-EXEC-01 | `tests/cases/20_exec.sh` |
| REQ-EXEC-02 | `tests/cases/20_exec.sh` |
| REQ-EXEC-03 | `tests/cases/20_exec.sh` |
| REQ-EXEC-04 | `tests/cases/20_exec.sh`, `tests/cases/50_pipelines.sh` |
| REQ-EXEC-05 | `tests/cases/20_exec.sh`, `tests/cases/50_pipelines.sh` |
| REQ-PIPE-01 | `tests/cases/50_pipelines.sh` |
| REQ-PIPE-02 | `tests/cases/50_pipelines.sh` |
| REQ-PIPE-03 | `tests/cases/50_pipelines.sh` |
| REQ-REDIR-01 | `tests/cases/40_redirections.sh`, `tests/cases/50_pipelines.sh` |
| REQ-REDIR-02 | `tests/cases/40_redirections.sh`, `tests/cases/50_pipelines.sh`, `tests/cases/70_edge_cases.sh` |
| REQ-REDIR-03 | `tests/cases/40_redirections.sh`, `tests/cases/50_pipelines.sh`, `tests/cases/70_edge_cases.sh` |
| REQ-REDIR-04 | `tests/cases/40_redirections.sh` |
| REQ-BG-01 | `tests/cases/60_jobs_signals.sh` |
| REQ-BG-02 | `tests/cases/60_jobs_signals.sh` |
| REQ-BG-03 | `tests/cases/60_jobs_signals.sh`, `tests/unit/test_jobs.c` |
| REQ-BG-04 | `tests/cases/60_jobs_signals.sh` |
| REQ-JOB-01 | `tests/cases/60_jobs_signals.sh`, `tests/unit/test_jobs.c` |
| REQ-JOB-02 | `tests/cases/60_jobs_signals.sh`, `tests/unit/test_jobs.c` |
| REQ-SIG-01 | `tests/cases/60_jobs_signals.sh`, `tests/unit/test_signals.c` |
| REQ-SIG-02 | `tests/cases/50_pipelines.sh`, `tests/cases/60_jobs_signals.sh`, `tests/unit/test_jobs.c`, `tests/unit/test_signals.c` |
| REQ-SIG-03 | `tests/cases/60_jobs_signals.sh` |
| REQ-SIG-04 | `tests/cases/20_exec.sh`, `tests/cases/50_pipelines.sh`, `tests/unit/test_jobs.c` |
| REQ-BI-01 | `tests/cases/30_builtins.sh` |
| REQ-BI-02 | `tests/cases/30_builtins.sh` |
| REQ-BI-03 | `tests/cases/30_builtins.sh` |
| REQ-BI-04 | `tests/cases/30_builtins.sh` |
| REQ-BI-05 | `tests/cases/60_jobs_signals.sh` |
| REQ-BI-06 | `tests/cases/35_environment.sh`, `tests/unit/test_builtins.c` |
| REQ-BI-07 | `tests/cases/30_builtins.sh`, `tests/cases/60_jobs_signals.sh` |
<!-- TRACE:END -->

## Spec-driven development

| Document | Purpose |
|---|---|
| [`specs/requirements.md`](specs/requirements.md) | Functional and non-functional requirements (`REQ-*`, `NFR-*`) |
| [`specs/design.md`](specs/design.md) | Architecture, data structures, key decisions, signal-safety audit |
| [`specs/tasks.md`](specs/tasks.md) | Milestones and tasks; each milestone: tests first (failing), then the minimum code, then sanitizers |

## Limitations and out of scope

Deliberately out of scope (documented limits, not oversights): glob expansion (`*.c`), arithmetic `$(())`, variable expansion (`$VAR`, `$?`), command substitution, shell functions, history / readline, full terminal process-group control (`tcsetpgrp`), `;`, `&&`, `||`, here-documents, `fg`/`bg`/Ctrl+Z job control.

Also worth knowing:

- mish does not expand `$NAME` itself. `export` / `unset` change the environment of the commands it runs (`sh -c 'echo $NAME'`); `export NAME` without a value is a no-op, because there are no shell variables separate from the environment.
- `exit` without an argument exits with status 0, as the spec says (bash would use the last command's status).
- A background pipeline is tracked by its last stage; its job text is the input line without the trailing `&`.
- At an interactive prompt, a `Done` notice that arrives while you are typing redraws the prompt; the half-typed text is still in the terminal's input buffer and runs when you press Enter, but it disappears from the screen.
- Developed and tested on Linux (WSL2, gcc). The code is plain POSIX and should build with clang or on macOS, but that was not tested, and parts of the test suite use Linux specifics (`/proc/self/fd`, GNU `stat`/`ps`).

## Project layout

```
mish-grid/
├── src/ include/        the interpreter
├── tests/
│   ├── unit/            unit tests (C)
│   ├── cases/           acceptance cases (bash), one file per area
│   ├── run_tests.sh     acceptance runner
│   ├── check_traceability.sh
│   └── check_signal_safety.sh
├── specs/               requirements.md, design.md, tasks.md
├── docs/                screenshots (img/, transcripts/, generator scripts)
└── Makefile
```
