# Simple execution: REQ-EXEC-01..05, REQ-SIG-04 (sourced by tests/run_tests.sh)

# REQ-EXEC-01: external commands are resolved through PATH.
mkdir -p "$T/bin"
printf '#!/bin/sh\necho from-custom-path\n' > "$T/bin/mytool"
chmod 755 "$T/bin/mytool"
out="$(PATH="$T/bin:$PATH" "$MISH" -c mytool 2>"$TMPDIR_CASES/err")"; st=$?
compare REQ-EXEC-01 "command found through PATH" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "from-custom-path" 0
check REQ-EXEC-01 "arguments reach the command" 'echo a b  c' "a b c" 0
check REQ-EXEC-01 "quoted arguments stay one argument" "sh -c 'echo \$#' x y" "1" 0
check REQ-EXEC-01 "command given with a slash" '/bin/echo slash' "slash" 0

# REQ-EXEC-02: command not found -> 127 and a message.
check REQ-EXEC-02 "unknown command" 'no_such_command_xyz' "" 127 "command not found"
check REQ-EXEC-02 "unknown path with a slash" '/no/such/dir/cmd' "" 127 "No such file"
check_stdin REQ-EXEC-02 "shell keeps running after 127" 'no_such_command_xyz\necho alive\n' "alive" 0

# REQ-EXEC-03: found but not executable -> 126.
: > "$T/noexec"; chmod 644 "$T/noexec"
check REQ-EXEC-03 "file without execute permission" "$T/noexec" "" 126 "Permission denied"
check REQ-EXEC-03 "a directory is not executable" "$T" "" 126 "Permission denied"

# REQ-EXEC-04: the status of the line is the status of its command.
check REQ-EXEC-04 "true" 'true' "" 0
check REQ-EXEC-04 "false" 'false' "" 1
check REQ-EXEC-04 "arbitrary exit status" "sh -c 'exit 7'" "" 7
check_stdin REQ-EXEC-04 "status follows the last command only" "sh -c 'exit 7'\ntrue\n" "" 0

# REQ-EXEC-05: a lone builtin runs in the parent process.
check_stdin REQ-EXEC-05 "cd in a lone builtin affects later commands" 'cd /\npwd\n' "/" 0
check_stdin REQ-EXEC-05 "exit in a lone builtin ends the shell" 'exit 4\necho never\n' "" 4

# REQ-SIG-04: a child killed by signal N yields 128 + N.
check REQ-SIG-04 "SIGKILL -> 137" "sh -c 'kill -KILL \$\$'" "" 137
check REQ-SIG-04 "SIGTERM -> 143" "sh -c 'kill -TERM \$\$'" "" 143
check REQ-SIG-04 "SIGSEGV-style signal 11 -> 139" "sh -c 'kill -SEGV \$\$'" "" 139

# Features that arrive in later milestones are refused explicitly, never run wrongly.
# (Tagged SCOPE-M3 on purpose: these do NOT count as coverage of REQ-PIPE-* / REQ-BG-*.)
check SCOPE-M3 "pipelines are refused until milestone 4" 'echo a | cat' "" 1 "not implemented"
check SCOPE-M3 "background jobs are refused until milestone 5" 'sleep 0 &' "" 1 "not implemented"
