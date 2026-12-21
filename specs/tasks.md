# mish-grid — Tasks

Per-milestone SDD loop: **1)** write the tests for the block's `REQ-*` (they must fail) → **2)** implement the minimum → **3)** `make test` and `make test-san` green → **4)** tick the tasks and move to the next block.

Status: `[ ]` pending · `[x]` done. Requirements live in `requirements.md`; the design in `design.md`.

## Milestone 0 — Foundations (days 1–2)
- [x] T-001 Review and freeze `requirements.md` and `design.md`.
- [x] T-002 Folder structure `src/ include/ tests/` and `.gitignore` (binaries, `*.o`).
- [x] T-003 `Makefile` with targets `all`, `san`, `test`, `test-san`, `unit`, `clean` and flags `-std=c11 -Wall -Wextra -Werror -pedantic`. *(NFR-BUILD-01)*
- [x] T-004 `tests/run_tests.sh` skeleton (a `check` helper and a summary report).
- [x] T-005 Initial README with an empty traceability table.

## Milestone 1 — Lexer (days 1–2)
- [x] T-010 Unit tests: REQ-LEX-01…08 (failing).
- [x] T-011 `lexer.h`/`lexer.c`: `Token`, `lexer_run`, `tokens_free`.
- [x] T-012 Glued operators, `>>` vs `>`. *(REQ-LEX-01)*
- [x] T-013 Single/double quotes and escapes. *(REQ-LEX-03/04/05)*
- [x] T-014 Unclosed quote → error, status 2. *(REQ-LEX-02)*
- [x] T-015 Empty line. *(REQ-LEX-06)*
- [x] T-016 Green under sanitizers (`make unit` builds with ASan/UBSan; the acceptance suite joins in milestone 3).

## Milestone 2 — Parser (days 1–2)
- [x] T-020 Unit tests: REQ-PARSE-01…04 (failing).
- [x] T-021 `parser.h`/`parser.c`: `Command`, `Redir`, `Pipeline`, `parser_run`, `pipeline_free`.
- [x] T-022 Syntax error validation with clear messages. *(REQ-PARSE-01/02)*
- [x] T-023 `pipeline_free` safe on partial pipelines (error paths). *(NFR-MEM-02)*
- [x] T-024 Green under sanitizers (`make unit` builds with ASan/UBSan).

## Milestone 3 — Simple execution, builtins and redirections (days 3–5)
- [x] T-030 Tests: REQ-MODE-01…04, REQ-EXEC-01…05, REQ-BI-01…04/07, REQ-REDIR-01/02/04 (failing).
- [x] T-031 `main.c`: mode detection, `-c`, `getline` loop, per-iteration cleanup. *(REQ-MODE)*
- [x] T-032 `exec.c`: `fork` + `execvp`, `waitpid`, statuses 126/127/128+N. *(REQ-EXEC, REQ-SIG-04)*
- [x] T-033 `builtins.c`: `cd`, `pwd`, `exit`. *(REQ-BI-01…04)*
- [x] T-034 Redirections `<`, `>`, `>>` with fd save/restore for builtins in the parent. *(REQ-REDIR-01/02, REQ-BI-07)*
- [x] T-035 Left-to-right ordering. *(REQ-REDIR-03)*
- [x] T-036 Green under `make test-san` (unit tests and acceptance suite, both with ASan/UBSan).

## Milestone 4 — Pipelines (days 6–8)
- [x] T-040 Tests: REQ-PIPE-01…03 and NFR-FD-01 (failing).
- [x] T-041 Create N−1 pipes and fork in order; `dup2` and close every fd. *(REQ-PIPE-02)*
- [x] T-042 Builtins inside a pipeline run in a child. *(REQ-EXEC-05)*
- [x] T-043 Wait for all children; status = last command. *(REQ-PIPE-03, REQ-EXEC-04)*
- [x] T-044 fd-leak test via `/proc/self/fd`. *(NFR-FD-01)*
- [x] T-045 16-stage pipeline without hanging.
- [x] T-046 Green under `make test-san`; suite repeated 5x under ASan/UBSan and 3x under CPU load without flakes; negative control: removing the parent's pipe close makes 24 cases fail.

## Milestone 5 — Signals, jobs and background (days 9–11)
- [x] T-050 Tests: REQ-BG-01…04, REQ-JOB-01/02, REQ-SIG-01…03, REQ-BI-05 (failing). Interactive cases run through a real pseudo-terminal (`script`).
- [x] T-051 `signals.c`: `sigaction` for SIGINT and SIGCHLD, `sig_atomic_t` flags. *(NFR-SIG-01)*
- [x] T-052 `jobs.c`: table of 64, add/remove, ids. *(REQ-JOB-02)*
- [x] T-053 Launch with `&`, `[id] pid` message, `setpgid`. *(REQ-BG-01/02)*
- [x] T-054 Reaping in the main loop and the `Done` message. *(REQ-BG-03, REQ-SIG-02)*
- [x] T-055 SIGINT at the prompt and in the foreground (status 130). *(REQ-SIG-01)*
- [x] T-056 `jobs` builtin. *(REQ-JOB-01)*
- [x] T-057 Children restore `SIG_DFL`. *(REQ-SIG-03)*
- [x] T-058 No-zombie and < 50 ms latency tests. *(NFR-PERF-01)*
- [x] T-059 Green under `make test-san`.

## Milestone 6 — Basic environment (optional, days 9–11)
- [x] T-060 REQ-BI-06 tests (failing): unit tests on the builtin plus acceptance cases in `tests/cases/35_environment.sh`.
- [x] T-061 `export VAR=value` and `unset VAR` with `setenv`/`unsetenv`.

## Milestone 7 — Wrap-up (days 12–14)
- [x] T-070 Edge cases: very long lines, EOF inside a quote, 64+ jobs, pipes with crossed redirections. *(NFR-ROB-01)*
- [x] T-071 Run the whole suite under ASan/UBSan (optionally valgrind); zero leaks. *(NFR-MEM-01)*
- [x] T-072 Audit handlers: nothing that is not async-signal-safe. *(NFR-SIG-01)*
- [x] T-073 README: diagram, usage, complete REQ → test table, scope limits, terminal demo (the screenshots themselves are T-076). *(NFR-DOC-01)*
- [x] T-074 Check `NFR-TEST-01`: a script verifying that every `REQ-*` appears in some test.
- [x] T-076 README screenshots: capture real `mish` sessions (prompt, pipelines, redirections, `jobs` and background job, Ctrl+C) as PNGs in `docs/img/` and embed them in the README. They must come from the actual binary, never mocked. *(NFR-DOC-01)*
- [x] T-075 Tag version `v0.1.0`.

## Definition of done (per task and per milestone)
1. The block's tests existed and failed before implementation.
2. Builds without warnings using the NFR-BUILD-01 flags.
3. `make test` and `make test-san` pass.
4. The README traceability table is up to date.
5. Everything is written in English (NFR-LANG-01).
