# mish-grid — Requirements

`mish` is an interactive and non-interactive command interpreter written in C11 on top of POSIX system calls (`fork`, `execvp`, `pipe`, `dup2`, `waitpid`, `sigaction`). Goal: demonstrate mastery of the process lifecycle, file descriptors, asynchronous signals and leak-free memory management. It is not meant to replace bash/zsh.

Every requirement has a **stable ID** that maps 1:1 to a test in `tests/run_tests.sh` (see `tasks.md` and the traceability table in the README).

## 1. Functional requirements

### 1.1 Execution modes (REQ-MODE)
| ID | Requirement |
|---|---|
| REQ-MODE-01 | With no arguments and a TTY on stdin, mish enters a REPL with the prompt `mish> ` (written to stderr, like bash, so stdout redirections never capture it). |
| REQ-MODE-02 | If stdin is not a TTY (script or redirection), it reads lines without printing a prompt. |
| REQ-MODE-03 | `mish -c "cmd"` runs `cmd` and exits with its exit status. Any other argument combination prints a usage message and exits with status 2. |
| REQ-MODE-04 | On EOF (Ctrl+D) in the REPL, mish exits with the status of the last command. |

### 1.2 Lexer (REQ-LEX)
| ID | Requirement |
|---|---|
| REQ-LEX-01 | Splits the operators `\|`, `<`, `>`, `>>`, `&` even without surrounding spaces (`ls\|grep foo>out.txt`). |
| REQ-LEX-02 | An unclosed quote yields a syntax error, exit status 2, and nothing is executed. |
| REQ-LEX-03 | Single quotes preserve their content literally. |
| REQ-LEX-04 | Double quotes preserve spaces and operators; `\` escapes `"` and `\` inside them. |
| REQ-LEX-05 | `\` outside quotes escapes the next character (including spaces and operators). |
| REQ-LEX-06 | Empty or whitespace-only lines are ignored without error. |
| REQ-LEX-07 | A trailing unescaped `\` at the end of the line is a syntax error (status 2); line continuation is not supported. |
| REQ-LEX-08 | Adjacent quoted/unquoted segments form a single word (`a"b c"d` → `ab cd`); `""` yields an empty word. |

### 1.3 Parser (REQ-PARSE)
| ID | Requirement |
|---|---|
| REQ-PARSE-01 | Syntax errors (`\| ls`, `ls \|`, `ls >`, `ls > > f`, `& ls`) print a clear message to stderr, exit status 2, nothing is executed. |
| REQ-PARSE-02 | `&` is only valid at the end of the line. |
| REQ-PARSE-03 | Builds a `Pipeline` of N `Command`s, each with a NULL-terminated `argv` and its `Redir`s. |
| REQ-PARSE-04 | Every command in a pipeline needs at least one word; a redirection-only command (`> f`) is a syntax error (status 2). An empty line is not an error: it parses to an empty pipeline that is not executed. |

### 1.4 Execution and pipelines (REQ-EXEC, REQ-PIPE)
| ID | Requirement |
|---|---|
| REQ-EXEC-01 | External commands are resolved through `PATH` with `execvp`. |
| REQ-EXEC-02 | Command not found: message on stderr and exit status 127. |
| REQ-EXEC-03 | Command found but not executable: exit status 126. |
| REQ-EXEC-04 | The exit status of a pipeline is that of its last command (`$?` semantics). |
| REQ-EXEC-05 | A lone builtin (no pipe) runs in the parent process; inside a pipeline it runs in a child. |
| REQ-PIPE-01 | `printf "a\nb\nc\n" \| grep b \| wc -l` prints `1` and leaves no descriptors open. |
| REQ-PIPE-02 | Supports pipelines of N stages (N ≥ 2, tested up to at least 16). |
| REQ-PIPE-03 | The parent waits for every child of a foreground pipeline. |

### 1.5 Redirections (REQ-REDIR)
| ID | Requirement |
|---|---|
| REQ-REDIR-01 | If `open()` fails, only that command fails, with status 1 and a message on stderr; the prompt continues. |
| REQ-REDIR-02 | `< f` redirects stdin; `> f` truncates/creates stdout; `>> f` appends. |
| REQ-REDIR-03 | Redirections are applied left to right after the pipes are wired: `cmd > a > b` creates/truncates `a` and leaves stdout pointing to `b`. |
| REQ-REDIR-04 | Files are created with mode `0666 & ~umask`. |

### 1.6 Background and jobs (REQ-BG, REQ-JOB)
| ID | Requirement |
|---|---|
| REQ-BG-01 | `sleep 0.2 &` prints `[1] <pid>` (to stderr, in every mode), returns the prompt in under 50 ms, and is reaped on completion without remaining in state Z (defunct). The line's status is 0. |
| REQ-BG-02 | A background job does not receive the keyboard SIGINT aimed at mish. |
| REQ-BG-03 | When a job finishes, `[id] Done  <cmdline>` (or `[id] Exit N  <cmdline>` when its status is non-zero) is printed to stderr before the next prompt, and its id is released. At an idle interactive prompt the notice appears without waiting for Enter. |
| REQ-BG-04 | The stdin of a background pipeline is `/dev/null` unless redirected explicitly, so a background job can never consume the shell's input (`cat &`). A background pipeline runs in its own process group. |
| REQ-JOB-01 | `jobs` lists active jobs on stdout: `[id] Running  <cmdline>`, in id order. `<cmdline>` is the line without its trailing `&`. Ids are the smallest free integer ≥ 1. |
| REQ-JOB-02 | The job table is bounded (64 entries); when full, launching another is rejected **before forking** with `mish: too many background jobs` and status 1. |

### 1.7 Signals (REQ-SIG)
| ID | Requirement |
|---|---|
| REQ-SIG-01 | Interactive mode only: SIGINT at the parent clears the current line and reprints the prompt; on a foreground child it terminates the child with status 130 (128 + SIGINT) while mish keeps running. A non-interactive mish keeps the default SIGINT action. |
| REQ-SIG-02 | SIGCHLD reaps finished children (in the main loop, never inside the handler); zombies never remain. |
| REQ-SIG-03 | Children restore `SIG_DFL` for SIGINT and SIGCHLD before `execvp`. |
| REQ-SIG-04 | A child killed by signal N yields status 128 + N. |

### 1.8 Builtins (REQ-BI)
| ID | Requirement |
|---|---|
| REQ-BI-01 | `cd dir` changes directory and updates `PWD`/`OLDPWD`; on error, message on stderr and status 1. |
| REQ-BI-02 | `cd` with no arguments goes to `$HOME`; if `HOME` is unset, error and status 1. |
| REQ-BI-03 | `pwd` prints the current directory. |
| REQ-BI-04 | `exit [code]` terminates mish with that code (0 by default; modulo 256). A non-numeric argument is an error with status 2 and too many arguments is an error with status 1; in both cases mish does **not** exit. |
| REQ-BI-05 | `jobs` (see REQ-JOB-01). |
| REQ-BI-06 | `export NAME=value ...` sets variables in mish's own environment, inherited by every command started afterwards (an empty value and a value containing `=` are fine). `export NAME` without a value leaves the environment unchanged. `export` alone lists the environment sorted by name as `NAME=value`. `unset NAME ...` removes variables; unknown names are not an error. `NAME` must match `[A-Za-z_][A-Za-z0-9_]*`: each invalid argument prints `mish: export: 'arg': not a valid identifier` (or `unset:`), the remaining arguments are still processed, and the status is 1. As for every builtin, only a lone foreground command changes the shell; inside a pipeline or with `&` it acts on a child. mish does not expand `$NAME` itself (out of scope): the variables are visible to the commands it runs. |
| REQ-BI-07 | Builtins honor redirections (`pwd > f`). |

### 1.9 Explicitly out of scope
Glob expansion (`*.c`), arithmetic `$(())`, variable expansion `$VAR`, command substitution, shell functions, history/readline, full terminal process-group control (`tcsetpgrp`), `;`, `&&`, `||`, here-documents. These limits are documented in the README.

## 2. Non-functional requirements

| ID | Requirement |
|---|---|
| NFR-PORT-01 | C11 on POSIX; Linux with gcc is the target platform (compatible with macOS/clang). |
| NFR-BUILD-01 | Compiles cleanly with `-std=c11 -Wall -Wextra -Werror -pedantic`. |
| NFR-MEM-01 | Zero leaks and zero errors under `-fsanitize=address,undefined` across the whole suite. |
| NFR-MEM-02 | Token[] and Pipeline memory lives for one REPL iteration and is released by `pipeline_free()`, including on error paths. |
| NFR-FD-01 | No descriptor leaks: after each line, the set of open fds equals the set before it. |
| NFR-SIG-01 | Async-signal-safe handlers: no `printf`, `malloc` or dynamic list manipulation; only `volatile sig_atomic_t` or writes to a static ring buffer. |
| NFR-PERF-01 | Background job launch latency < 50 ms. |
| NFR-TEST-01 | Every `REQ-*` has at least one automated test that references it by ID (a row marked **[deferred]** would be the only exemption; none is deferred now). `tests/check_traceability.sh` enforces this, rejects test tags that match no requirement, and keeps the README table in sync. |
| NFR-DOC-01 | README with diagram, REQ → test traceability table, scope limits, and screenshots of real `mish` sessions (stored in `docs/img/`). |
| NFR-ROB-01 | No user input causes a crash; lines of arbitrary length are supported (getline). |
| NFR-LANG-01 | All project artifacts (code, comments, messages, docs, commit messages, repo metadata) are written in English. |
