# Execution modes: REQ-MODE-01..04 (sourced by tests/run_tests.sh)

# REQ-MODE-01: with a TTY on stdin, the REPL shows the "mish> " prompt (on stderr).
if command -v script >/dev/null 2>&1; then
    out="$(printf 'echo hi\nexit\n' | script -qec "$MISH" /dev/null 2>&1 | tr -d '\r')"
    if [[ "$out" == *"mish> "* && "$out" == *"hi"* ]]; then
        report REQ-MODE-01 "prompt is shown when stdin is a TTY" 0
    else
        report REQ-MODE-01 "prompt is shown when stdin is a TTY" 1 "output was: [$out]"
    fi
else
    skip REQ-MODE-01 "prompt is shown when stdin is a TTY" "'script' not installed"
fi

# REQ-MODE-02: no prompt when stdin is not a TTY (neither on stdout nor stderr).
out="$(printf 'echo hi\n' | "$MISH" 2>&1)"
compare REQ-MODE-02 "no prompt when stdin is a pipe" "$out" "" 0 "hi" 0
check_stdin REQ-MODE-02 "script from stdin runs every line" 'echo one\necho two\n' $'one\ntwo' 0
check_stdin REQ-MODE-02 "blank lines are skipped" '\n\n  \necho ok\n' "ok" 0

# REQ-MODE-03: -c runs a command and exits with its status.
check REQ-MODE-03 "-c runs a command" 'echo hi' "hi" 0
check REQ-MODE-03 "-c propagates a failing status" 'false' "" 1
check REQ-MODE-03 "-c propagates exit N" 'exit 5' "" 5
out="$("$MISH" -c 2>"$TMPDIR_CASES/err")"; st=$?
compare REQ-MODE-03 "-c without a command prints usage" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "" 2 "usage"
out="$("$MISH" --bogus 2>"$TMPDIR_CASES/err")"; st=$?
compare REQ-MODE-03 "unknown option prints usage" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "" 2 "usage"

# REQ-MODE-04: at EOF mish exits with the status of the last command.
check_stdin REQ-MODE-04 "EOF after a failing command" 'false\n' "" 1
check_stdin REQ-MODE-04 "EOF after a successful command" 'false\ntrue\n' "" 0
check_stdin REQ-MODE-04 "EOF on empty input" '' "" 0
check_stdin REQ-MODE-04 "exit stops reading further lines" 'echo a\nexit 3\necho b\n' "a" 3
check_stdin REQ-MODE-04 "last line without a trailing newline still runs" 'echo tail' "tail" 0

# Syntax errors reach the user with status 2 and nothing is executed
# (REQ-LEX-02, REQ-PARSE-01 end to end).
check REQ-LEX-02 "unclosed quote: status 2, message, nothing runs" "echo 'abc" "" 2 "unclosed quote"
check REQ-PARSE-01 "leading pipe is a syntax error" '| ls' "" 2 "missing command"
check REQ-PARSE-01 "redirection without target" 'ls >' "" 2 "redirection target"
check_stdin REQ-PARSE-01 "a syntax error executes nothing" "echo hi > $T/syntax_a |\n" "" 2 "syntax error"
[[ ! -e "$T/syntax_a" ]] && report REQ-PARSE-01 "the file of a rejected line is never created" 0 \
    || report REQ-PARSE-01 "the file of a rejected line is never created" 1 "$T/syntax_a exists"
check_stdin REQ-PARSE-01 "the prompt loop continues after a syntax error" '| ls\necho next\n' "next" 0
