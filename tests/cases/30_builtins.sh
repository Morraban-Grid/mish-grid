# Builtins: REQ-BI-01..04, REQ-BI-07 (sourced by tests/run_tests.sh)

START_DIR="$(pwd -P)"

# REQ-BI-03: pwd prints the current directory.
check REQ-BI-03 "pwd" 'pwd' "$START_DIR" 0
check_stdin REQ-BI-03 "pwd after cd" 'cd /tmp\npwd\n' "$(cd /tmp && pwd -P)" 0

# REQ-BI-01: cd changes directory and maintains PWD / OLDPWD.
check_stdin REQ-BI-01 "cd to an absolute path" "cd $T\npwd\n" "$(cd "$T" && pwd -P)" 0
check_stdin REQ-BI-01 "relative cd" "cd $T\nmkdir sub\ncd sub\npwd\n" "$(cd "$T" && pwd -P)/sub" 0
check_stdin REQ-BI-01 "PWD and OLDPWD are updated" \
    "cd /tmp\nsh -c 'echo \$PWD:\$OLDPWD'\n" "$(cd /tmp && pwd -P):$START_DIR" 0
check REQ-BI-01 "cd to a missing directory fails with status 1" 'cd /no/such/dir_xyz' "" 1 "cd: /no/such/dir_xyz"
check REQ-BI-01 "cd to a file fails with status 1" "cd $T/noexec" "" 1 "cd:"
check REQ-BI-01 "cd with too many arguments" 'cd /tmp /' "" 1 "too many arguments"
check_stdin REQ-BI-01 "a failed cd leaves the directory unchanged" 'cd /no/such/dir_xyz\npwd\n' "$START_DIR" 0 "cd:"

# REQ-BI-02: cd without arguments goes to $HOME.
out="$(printf 'cd\npwd\n' | HOME="$T" "$MISH" 2>"$TMPDIR_CASES/err")"; st=$?
compare REQ-BI-02 "cd with no arguments goes to HOME" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "$(cd "$T" && pwd -P)" 0
out="$(env -u HOME "$MISH" -c cd 2>"$TMPDIR_CASES/err")"; st=$?
compare REQ-BI-02 "cd with HOME unset fails" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "" 1 "HOME not set"
out="$(HOME= "$MISH" -c cd 2>"$TMPDIR_CASES/err")"; st=$?
compare REQ-BI-02 "cd with an empty HOME fails" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "" 1 "HOME not set"

# REQ-BI-04: exit [code].
check REQ-BI-04 "exit defaults to 0" 'exit' "" 0
check REQ-BI-04 "exit N" 'exit 42' "" 42
check REQ-BI-04 "exit is taken modulo 256 (256 -> 0)" 'exit 256' "" 0
check REQ-BI-04 "exit is taken modulo 256 (-1 -> 255)" 'exit -1' "" 255
check_stdin REQ-BI-04 "non-numeric argument: status 2, shell keeps running" 'exit abc\necho still\n' "still" 0 "numeric argument required"
check REQ-BI-04 "non-numeric argument reports status 2" 'exit abc' "" 2 "numeric argument required"
check REQ-BI-04 "partially numeric argument is rejected" 'exit 12x' "" 2 "numeric argument required"
check_stdin REQ-BI-04 "too many arguments: status 1, shell keeps running" 'exit 1 2\necho still\n' "still" 0 "too many arguments"
check REQ-BI-04 "too many arguments reports status 1" 'exit 1 2' "" 1 "too many arguments"

# REQ-BI-07: builtins honor redirections, and stdout is restored afterwards.
check_stdin REQ-BI-07 "pwd > file" "pwd > $T/pwd.out\ncat $T/pwd.out\n" "$START_DIR" 0
check_stdin REQ-BI-07 "stdout is restored after a redirected builtin" \
    "pwd > $T/pwd2.out\necho after\n" "after" 0
check_stdin REQ-BI-07 "pwd >> file appends" \
    "pwd >> $T/pwd3.out\npwd >> $T/pwd3.out\ncat $T/pwd3.out\n" "$START_DIR"$'\n'"$START_DIR" 0
check REQ-BI-07 "a redirection that fails skips the builtin" "pwd > /no/such/dir/f" "" 1 "/no/such/dir/f"
check_stdin REQ-BI-07 "a failed redirection leaves stdout usable" "pwd > /no/such/dir/f\necho ok\n" "ok" 0
