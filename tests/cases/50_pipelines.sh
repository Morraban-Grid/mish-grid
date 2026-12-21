# Pipelines: REQ-PIPE-01..03, REQ-EXEC-04/05 and REQ-REDIR in pipelines, NFR-FD-01
# (sourced by tests/run_tests.sh)
#
# Careful with first stages in stdin-script mode: a first stage that reads stdin
# (e.g. a bare `cat`) would swallow the remaining script lines.

START_DIR="$(pwd -P)"
FD_EXPECTED=$'0\n1\n2\n3' # `ls /proc/self/fd`: 0,1,2 plus ls's own directory handle

# REQ-PIPE-01: data flows through the stages and EOF reaches every reader.
check REQ-PIPE-01 "printf | grep | wc -l" 'printf "a\nb\nc\n" | grep b | wc -l' "1" 0
check REQ-PIPE-01 "two stages" 'echo hi | cat' "hi" 0
check REQ-PIPE-01 "EOF reaches the reader (no write end left open in the parent)" \
    'echo done | cat | cat' "done" 0
check REQ-PIPE-01 "no descriptors leak into the stages" 'ls /proc/self/fd | cat' "$FD_EXPECTED" 0
check_stdin REQ-PIPE-01 "no descriptors leak into the shell afterwards" \
    'echo a | cat\nls /proc/self/fd\n' $'a\n0\n1\n2\n3' 0
check REQ-PIPE-01 "a large stream does not deadlock" 'head -c 1000000 /dev/zero | wc -c' "1000000" 0
check REQ-PIPE-01 "a writer killed by SIGPIPE does not hang the pipeline" 'yes | head -n 3' $'y\ny\ny' 0
check REQ-PIPE-01 "a quoted pipe is an ordinary character" 'echo "a|b" | cat' "a|b" 0

# REQ-PIPE-02: N stages.
check REQ-PIPE-02 "2 stages" 'echo x | cat' "x" 0
check REQ-PIPE-02 "3 stages" 'echo x | cat | cat' "x" 0
cmd16="echo x"; for ((i = 1; i < 16; i++)); do cmd16+=" | cat"; done
check REQ-PIPE-02 "16 stages" "$cmd16" "x" 0
cmd100="echo x"; for ((i = 1; i < 100; i++)); do cmd100+=" | cat"; done
check REQ-PIPE-02 "100 stages" "$cmd100" "x" 0

# NFR-FD-01: many consecutive pipelines must not accumulate descriptors.
loop_input=""; for ((i = 0; i < 300; i++)); do loop_input+="echo a | cat > /dev/null\n"; done
loop_input+='ls /proc/self/fd\n'
check_stdin NFR-FD-01 "300 consecutive pipelines leave no descriptors behind" "$loop_input" "$FD_EXPECTED" 0
check_stdin NFR-FD-01 "failing stages do not leak either" \
    'no_such_cmd_xyz | cat\necho a | no_such_cmd_xyz\nls /proc/self/fd\n' "$FD_EXPECTED" 0 "command not found"
if command -v ps >/dev/null 2>&1; then
    check_stdin REQ-SIG-02 "no zombie children after pipelines" \
        "echo a | cat > /dev/null\nsh -c 'ps -o stat= --ppid \$PPID | tr -d \" \\\\n\"'\n" "S" 0
else
    skip REQ-SIG-02 "no zombie children after pipelines" "'ps' not installed"
fi

# REQ-PIPE-03: the shell waits for every stage of a foreground pipeline.
check_stdin REQ-PIPE-03 "a slow first stage is awaited even if the last stage exits early" \
    "sh -c 'sleep 0.3; echo done > $T/p3' | true\ncat $T/p3\n" "done" 0
check_stdin REQ-PIPE-03 "a slow middle stage is awaited" \
    "echo x | sh -c 'sleep 0.3; echo mid > $T/p3b' | cat\ncat $T/p3b\n" "mid" 0

# REQ-EXEC-04: the status of a pipeline is the status of its last command.
check REQ-EXEC-04 "true | false" 'true | false' "" 1
check REQ-EXEC-04 "false | true" 'false | true' "" 0
check REQ-EXEC-04 "status of the last stage" "true | sh -c 'exit 5'" "" 5
check REQ-EXEC-04 "an earlier failing stage is ignored" "sh -c 'exit 9' | cat" "" 0
check REQ-EXEC-04 "a missing last command gives 127" 'echo hi | no_such_cmd_xyz' "" 127 "command not found"
check REQ-EXEC-04 "a missing first command does not stop the pipeline" 'no_such_cmd_xyz | echo still' "still" 0 "command not found"
check REQ-SIG-04 "a stage killed by a signal gives 128+N when it is the last" \
    "echo x | sh -c 'kill -KILL \$\$'" "" 137

# REQ-EXEC-05: inside a pipeline even builtins run in a child.
check_stdin REQ-EXEC-05 "cd in a pipeline does not change the shell" 'cd /tmp | cat\npwd\n' "$START_DIR" 0
check_stdin REQ-EXEC-05 "exit in a pipeline does not end the shell" 'exit 3 | cat\necho alive\n' "alive" 0
check REQ-EXEC-05 "a builtin can feed a pipeline" 'pwd | cat' "$START_DIR" 0
check REQ-EXEC-05 "a builtin can end a pipeline" 'echo ignored | pwd' "$START_DIR" 0
check REQ-EXEC-05 "the status of a builtin stage is the pipeline status" 'echo x | exit 6' "" 6
check_stdin REQ-EXEC-05 "a redirected builtin stage writes to the file, not the pipe" \
    "pwd > $T/pb | wc -c\ncat $T/pb\n" $'0\n'"$START_DIR" 0

# Redirections combined with pipes: pipes are wired first, then redirections win (REQ-REDIR-03).
check_stdin REQ-REDIR-03 "stdout redirection overrides the pipe" \
    "echo hi > $T/rp1 | cat\ncat $T/rp1\n" "hi" 0
check_stdin REQ-REDIR-03 "stdin redirection overrides the pipe" \
    "echo file-data > $T/rp2\necho pipe-data | cat < $T/rp2\n" "file-data" 0
check_stdin REQ-REDIR-02 "< on the first stage and > on the last" \
    "echo abc > $T/rp3\ncat < $T/rp3 | tr a-z A-Z > $T/rp3b\ncat $T/rp3b\n" "ABC" 0
check_stdin REQ-REDIR-02 ">> on the last stage" \
    "echo one | cat >> $T/rp4\necho two | cat >> $T/rp4\ncat $T/rp4\n" $'one\ntwo' 0

# REQ-REDIR-01: a failing redirection fails only its own stage.
check REQ-REDIR-01 "failing < on an earlier stage; the last stage still runs" \
    "cat < $T/missing_in | echo next" "next" 0 "missing_in"
check REQ-REDIR-01 "failing > on the last stage gives status 1" \
    'echo hi | cat > /no/such/dir/x' "" 1 "/no/such/dir/x"
check_stdin REQ-REDIR-01 "the loop continues after a failed pipeline" \
    "echo hi | cat > /no/such/dir/x\necho next\n" "next" 0 "/no/such/dir/x"

# Syntax errors inside pipelines run nothing at all (REQ-PARSE-01).
check_stdin REQ-PARSE-01 "a bad last stage rejects the whole line" \
    "echo hi > $T/never | cat |\n" "" 2 "missing command"
[[ ! -e "$T/never" ]] && report REQ-PARSE-01 "no stage of a rejected pipeline ran" 0 \
    || report REQ-PARSE-01 "no stage of a rejected pipeline ran" 1 "$T/never exists"
