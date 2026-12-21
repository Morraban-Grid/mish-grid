# Redirections: REQ-REDIR-01..04 (sourced by tests/run_tests.sh)

# REQ-REDIR-02: <, > and >>.
check_stdin REQ-REDIR-02 "> creates the file" "echo hi > $T/r1\ncat $T/r1\n" "hi" 0
check_stdin REQ-REDIR-02 "> truncates an existing file" \
    "echo a-long-line > $T/r2\necho x > $T/r2\ncat $T/r2\n" "x" 0
check_stdin REQ-REDIR-02 ">> appends" \
    "echo a >> $T/r3\necho b >> $T/r3\ncat $T/r3\n" $'a\nb' 0
check_stdin REQ-REDIR-02 "< feeds stdin" "echo data > $T/r4\ncat < $T/r4\n" "data" 0
check_stdin REQ-REDIR-02 "redirection before the command" "> $T/r5 echo pre\ncat $T/r5\n" "pre" 0
check_stdin REQ-REDIR-02 "< and > together" \
    "echo xyz > $T/r6\ncat < $T/r6 > $T/r6b\ncat $T/r6b\n" "xyz" 0
check_stdin REQ-REDIR-02 "operators without spaces" "echo glued>$T/r7\ncat<$T/r7\n" "glued" 0
check_stdin REQ-REDIR-02 "quoted > is an ordinary argument" "echo '>' $T/r8\n" "> $T/r8" 0
[[ ! -e "$T/r8" ]] && report REQ-REDIR-02 "quoted > creates no file" 0 \
    || report REQ-REDIR-02 "quoted > creates no file" 1 "$T/r8 exists"
check_stdin REQ-REDIR-02 "stderr is not redirected by >" \
    "sh -c 'echo err >&2' > $T/r9\ncat $T/r9\n" "" 0 "err"

# REQ-REDIR-01: a failing open() fails only that command.
check REQ-REDIR-01 "missing input file" "cat < $T/missing_input" "" 1 "missing_input"
check REQ-REDIR-01 "unwritable output path" 'echo x > /no/such/dir/out' "" 1 "/no/such/dir/out"
check_stdin REQ-REDIR-01 "the prompt loop continues after a failed redirection" \
    "cat < $T/missing_input\necho next\n" "next" 0 "No such file"
check_stdin REQ-REDIR-01 "the command is not executed when open fails" \
    "touch $T/marker_before < $T/missing_input\n" "" 1 "missing_input"
[[ ! -e "$T/marker_before" ]] && report REQ-REDIR-01 "no side effects from a failed command" 0 \
    || report REQ-REDIR-01 "no side effects from a failed command" 1 "$T/marker_before exists"
check REQ-REDIR-01 "writing into a directory fails" "echo x > $T" "" 1 "Is a directory"

# REQ-REDIR-03: left to right; the last redirection of a stream wins.
check_stdin REQ-REDIR-03 "cmd > a > b: a is created empty, output lands in b" \
    "echo hi > $T/a1 > $T/b1\ncat $T/a1\ncat $T/b1\n" "hi" 0
[[ -e "$T/a1" && ! -s "$T/a1" ]] && report REQ-REDIR-03 "the first target exists and is empty" 0 \
    || report REQ-REDIR-03 "the first target exists and is empty" 1 "$T/a1 missing or not empty"
check_stdin REQ-REDIR-03 "a failing later redirection still creates the earlier file" \
    "echo hi > $T/a2 > /no/such/dir/x\n" "" 1 "/no/such/dir/x"
[[ -e "$T/a2" ]] && report REQ-REDIR-03 "earlier targets are opened before a later failure" 0 \
    || report REQ-REDIR-03 "earlier targets are opened before a later failure" 1 "$T/a2 was not created"
check_stdin REQ-REDIR-03 "the last < wins" \
    "echo one > $T/i1\necho two > $T/i2\ncat < $T/i1 < $T/i2\n" "two" 0

# REQ-REDIR-04: creation mode is 0666 & ~umask.
(umask 027; "$MISH" -c "echo x > $T/perm1")
mode="$(stat -c %a "$T/perm1" 2>/dev/null)"
[[ "$mode" == "640" ]] && report REQ-REDIR-04 "umask 027 gives mode 640" 0 \
    || report REQ-REDIR-04 "umask 027 gives mode 640" 1 "mode was [$mode]"
(umask 000; "$MISH" -c "echo x > $T/perm2")
mode="$(stat -c %a "$T/perm2" 2>/dev/null)"
[[ "$mode" == "666" ]] && report REQ-REDIR-04 "umask 000 gives mode 666" 0 \
    || report REQ-REDIR-04 "umask 000 gives mode 666" 1 "mode was [$mode]"

# NFR-FD-01: redirections must not leak descriptors into later commands.
# `ls /proc/self/fd` lists what the child inherited: 0,1,2 plus ls's own directory handle (3).
FD_EXPECTED=$'0\n1\n2\n3'
check_stdin NFR-FD-01 "a fresh command inherits only 0,1,2" 'ls /proc/self/fd\n' "$FD_EXPECTED" 0
check_stdin NFR-FD-01 "no leak after redirected external commands" \
    "echo a > $T/fd1\ncat < $T/fd1 > $T/fd2\nls /proc/self/fd\n" "$FD_EXPECTED" 0
check_stdin NFR-FD-01 "no leak after redirected builtins" \
    "pwd > $T/fd3\npwd >> $T/fd3\nls /proc/self/fd\n" "$FD_EXPECTED" 0
check_stdin NFR-FD-01 "no leak after failed redirections" \
    "cat < $T/nope\npwd > /no/such/dir/f\nls /proc/self/fd\n" "$FD_EXPECTED" 0 "No such file"
