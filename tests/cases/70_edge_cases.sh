# Edge cases and robustness: NFR-ROB-01, NFR-FD-01, NFR-MEM-01 (sourced by tests/run_tests.sh)
# Every case also runs through the sanitizer safety net in compare() when MISH is the ASan build.

FD_EXPECTED=$'0\n1\n2\n3'

# ---- very long input -------------------------------------------------------------------

long100k="$(head -c 100000 /dev/zero | tr '\0' a)"
long1m="$(head -c 1000000 /dev/zero | tr '\0' a)"
check REQ-LEX-01 "a 100 KB word reaches an external command intact" "echo $long100k" "$long100k" 0
check_stdin REQ-PARSE-03 "a 1 MB word survives lexer and parser (builtin)" "pwd $long1m\n" "$(pwd -P)" 0
words="$(yes a | head -n 100000 | tr '\n' ' ')"
check_stdin REQ-PARSE-03 "100000 arguments" "pwd $words\n" "$(pwd -P)" 0
check_stdin NFR-ROB-01 "an argument too long for execve fails cleanly and the shell survives" \
    "echo $long1m\necho alive\n" "alive" 0 "Argument list too long"
check NFR-ROB-01 "an argument too long for execve gives status 126" "echo $long1m" "" 126 "Argument list too long"
many_redirs="echo hi"; for ((i = 0; i < 500; i++)); do many_redirs+=" > $T/many$((i % 5))"; done
check_stdin REQ-REDIR-03 "500 redirections: the last one wins" "$many_redirs\ncat $T/many4\n" "hi" 0

# ---- malformed input -------------------------------------------------------------------

check_stdin REQ-LEX-02 "EOF inside a quote, no trailing newline" 'echo "abc' "" 2 "unclosed quote"
check_stdin REQ-LEX-02 "a bad line does not poison the next one" 'echo "abc\necho ok\n' "ok" 0 "unclosed quote"
check_stdin REQ-LEX-07 "backslash at EOF" 'echo \\' "" 2 "trailing backslash"
check_stdin NFR-ROB-01 "a NUL byte ends the line like a C string (no crash)" 'echo a\0b\necho next\n' $'a\nnext' 0
check NFR-ROB-01 "an empty command name" '""' "" 127 "command not found"
check NFR-ROB-01 "an enormous directory name fails cleanly" "cd $long100k" "" 1 "cd:"
check NFR-ROB-01 "operators only" '| | |' "" 2 "missing command"
check NFR-ROB-01 "redirection operators only" '> > >' "" 2 "redirection target"

# ---- crossed redirections and pipes --------------------------------------------------------

check_stdin REQ-REDIR-03 "a redirection on the last stage replaces the pipe input" \
    "echo aaaa > $T/c_in1\necho bb > $T/c_in2\ncat < $T/c_in1 | wc -c > $T/c_out < $T/c_in2\ncat $T/c_out\n" "3" 0
check_stdin REQ-REDIR-03 "every stage redirected away from the pipes" \
    "echo x > /dev/null | cat > $T/c_x | cat > /dev/null\ncat $T/c_x\n" "" 0
check_stdin REQ-REDIR-02 "input and output on a middle stage" \
    "echo mid > $T/c_m\necho start | cat < $T/c_m > $T/c_m2 | cat\ncat $T/c_m2\n" "mid" 0

# ---- many lines, no accumulation ---------------------------------------------------------------

lines=""; for ((i = 0; i < 1500; i++)); do lines+="true\n"; done
check_stdin NFR-FD-01 "1500 consecutive commands leave no descriptors behind" "${lines}ls /proc/self/fd\n" "$FD_EXPECTED" 0

# ---- closed standard descriptors --------------------------------------------------------------------
# With 0 or 1 closed, open() and pipe() hand back descriptors 0/1 themselves, where dup2(fd, fd)
# does nothing and O_CLOEXEC would silently close the stream of the command at exec.

echo data > "$T/cl_in"
out="$("$MISH" -c "cat < $T/cl_in" <&- 2>"$TMPDIR_CASES/err")"; st=$?
compare NFR-ROB-01 "< works when stdin was closed" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "data" 0

"$MISH" -c "echo x > $T/cl_out" >&- 2>"$TMPDIR_CASES/err"; st=$?
compare NFR-ROB-01 "> works when stdout was closed" "$(cat "$T/cl_out" 2>/dev/null)" "$(cat "$TMPDIR_CASES/err")" "$st" "x" 0

printf 'echo piped | cat > %s\n' "$T/cl_pipe" | "$MISH" >&- 2>"$TMPDIR_CASES/err"; st=$?
compare NFR-ROB-01 "a pipeline works when stdout was closed" "$(cat "$T/cl_pipe" 2>/dev/null)" "$(cat "$TMPDIR_CASES/err")" "$st" "piped" 0

out="$(printf 'echo through | cat\n' | "$MISH" 2>"$TMPDIR_CASES/err")"; st=$?
compare NFR-ROB-01 "a pipeline works with the usual descriptors" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "through" 0

# stdin closed AND a pipeline: the pipe's read end takes descriptor 0.
out="$("$MISH" -c "echo viapipe | cat" <&- 2>"$TMPDIR_CASES/err")"; st=$?
compare NFR-ROB-01 "a pipeline works when stdin was closed" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "viapipe" 0

# A redirected builtin must not leave its file open as the (formerly closed) stdout.
printf 'pwd > %s\necho after\n' "$T/cl_b" | "$MISH" >&- 2>"$TMPDIR_CASES/err"; st=$?
# The file must hold only pwd's line; `echo after` has no stdout, so it fails (status 1) instead of
# appending to the file the builtin used.
compare NFR-ROB-01 "a redirected builtin does not leak its file into a closed stdout" \
    "$(cat "$T/cl_b" 2>/dev/null)" "$(cat "$TMPDIR_CASES/err")" "$st" "$(pwd -P)" 1

out="$("$MISH" <&- 2>"$TMPDIR_CASES/err")"; st=$?
compare NFR-ROB-01 "closed stdin means EOF" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "" 0
"$MISH" -c 'pwd' >&- 2>"$TMPDIR_CASES/err"; st=$?
compare NFR-ROB-01 "writing to a closed stdout does not crash" "" "$(cat "$TMPDIR_CASES/err")" "$([[ $st -le 1 ]] && echo 0 || echo "$st")" "" 0

# ---- resource exhaustion ----------------------------------------------------------------------------------

cmd100="echo x"; for ((i = 1; i < 100; i++)); do cmd100+=" | cat"; done
out="$( (ulimit -n 40; "$MISH" -c "$cmd100") 2>"$TMPDIR_CASES/err")"; st=$?
compare NFR-ROB-01 "running out of descriptors fails the line cleanly (status 1)" \
    "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "" 1 "Too many open files"
out="$( (ulimit -n 40; printf '%s\necho alive\nls /proc/self/fd\n' "$cmd100" | "$MISH") 2>"$TMPDIR_CASES/err")"; st=$?
compare NFR-FD-01 "after a failed pipeline nothing leaked and the shell goes on" \
    "$out" "$(cat "$TMPDIR_CASES/err")" "$st" $'alive\n0\n1\n2\n3' 0 "Too many open files"

# ---- deterministic fuzz ----------------------------------------------------------------------------------------

mkdir -p "$T/fuzz"
# Minimal PATH below: on WSL the default one lists slow /mnt/c mounts and every unknown command
# (most random lines) would be searched there, which times the test out without telling us anything.
MISH_ABS="$(cd "$(dirname "$MISH")" && pwd)/$(basename "$MISH")" # the run below happens in another directory
fuzz="$(awk 'BEGIN {
    srand(42); n = split("a,b,|,<,>,&,\047,\",\\,\t, ,x", al, ",")
    for (i = 0; i < 3000; i++) { len = int(rand() * 12); line = ""
        for (j = 0; j < len; j++) line = line al[int(rand() * n) + 1]
        print line } }')"
( cd "$T/fuzz" && printf '%s\nls /proc/self/fd\n' "$fuzz" | PATH=/usr/bin:/bin ${TIMEOUT[@]+"${TIMEOUT[@]}"} "$MISH_ABS" >"$TMPDIR_CASES/fuzz.out" 2>"$TMPDIR_CASES/fuzz.err" ); st=$?
fuzz_err="$(cat "$TMPDIR_CASES/fuzz.err")"
# The last line is `ls`, so a healthy run ends with status 0 (124 = hang, 134/139 = crash).
if [[ "$st" == 0 && "$fuzz_err" != *"Sanitizer"* && "$fuzz_err" != *"runtime error:"* ]]; then
    report NFR-ROB-01 "3000 random lines of operators and quotes: no crash, hang or sanitizer report" 0
else
    report NFR-ROB-01 "3000 random lines of operators and quotes: no crash, hang or sanitizer report" 1 \
        "status=$st stderr tail: $(tail -n 3 "$TMPDIR_CASES/fuzz.err")"
fi
if [[ "$(tail -n 4 "$TMPDIR_CASES/fuzz.out")" == "$FD_EXPECTED" ]]; then
    report NFR-FD-01 "after the fuzz run only descriptors 0-3 are open" 0
else
    report NFR-FD-01 "after the fuzz run only descriptors 0-3 are open" 1 "tail: $(tail -n 6 "$TMPDIR_CASES/fuzz.out" | tr '\n' ' ')"
fi
