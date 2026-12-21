# Background jobs and signals: REQ-BG-01..04, REQ-JOB-01/02, REQ-BI-05,
# REQ-SIG-01..03 (sourced by tests/run_tests.sh)
#
# Interactive behaviour (Ctrl+C, asynchronous notices) is exercised through a real
# pseudo-terminal using util-linux `script`; those cases are skipped if it is missing.

now_ns() { date +%s%N; }

# ---- REQ-BG-01: launch message, pid, latency, status ---------------------------

out="$(printf 'sleep 1 &\n' | "$MISH" 2>&1 >/dev/null)"
if [[ "$out" =~ ^\[1\]\ ([0-9]+)$ ]]; then
    report REQ-BG-01 "prints [1] <pid> on stderr" 0
else
    report REQ-BG-01 "prints [1] <pid> on stderr" 1 "stderr was [$out]"
fi

# stderr goes to a file, not a pipe: the background job inherits it and would keep a pipe open.
"$MISH" -c 'sleep 2 &' 2>"$TMPDIR_CASES/bgerr" >/dev/null
bgpid="$(sed -n 's/^\[1\] \([0-9][0-9]*\)$/\1/p' "$TMPDIR_CASES/bgerr")"
if [[ -n "$bgpid" ]] && kill -0 "$bgpid" 2>/dev/null && [[ "$(ps -o comm= -p "$bgpid" 2>/dev/null)" == "sleep" ]]; then
    report REQ-BG-01 "the printed pid is the running job" 0
else
    report REQ-BG-01 "the printed pid is the running job" 1 "pid [$bgpid] is not a live sleep"
fi
[[ -n "$bgpid" ]] && kill "$bgpid" 2>/dev/null

check REQ-BG-01 "a background launch has status 0" 'false &' "" 0 "[1] "
check REQ-BG-01 "the launcher does not wait for the job" 'sleep 0.2 &' "" 0 "[1] "

# Latency: compare against a no-op so shell start-up cost cancels out.
min_ms() { # min_ms INPUT  -> minimum wall time in ms of 5 runs
    local best=999999 i t0 t1 ms
    for i in 1 2 3 4 5; do
        t0=$(now_ns); printf '%b' "$1" | "$MISH" >/dev/null 2>&1; t1=$(now_ns)
        ms=$(( (t1 - t0) / 1000000 )); (( ms < best )) && best=$ms
    done
    echo "$best"
}
base_ms="$(min_ms 'true\n')"; bg_ms="$(min_ms 'sleep 0.2 &\n')"
if (( bg_ms - base_ms < 50 )); then
    report REQ-BG-01 "launch adds < 50 ms (NFR-PERF-01)" 0
else
    report REQ-BG-01 "launch adds < 50 ms (NFR-PERF-01)" 1 "base ${base_ms} ms, with background launch ${bg_ms} ms"
fi

# ---- REQ-SIG-02 / REQ-BG-01: reaping, no zombies --------------------------------

if command -v ps >/dev/null 2>&1; then
    check_stdin REQ-SIG-02 "a finished background job leaves no zombie" \
        "sleep 0.2 &\nsleep 0.6\nsh -c 'ps -o stat= --ppid \$PPID | tr -d \" \\\\n\"'\n" "S" 0 "[1] "
    check_stdin REQ-SIG-02 "a background pipeline leaves no zombie either" \
        "sleep 0.1 | cat &\nsleep 0.5\nsh -c 'ps -o stat= --ppid \$PPID | tr -d \" \\\\n\"'\n" "S" 0 "[1] "
else
    skip REQ-SIG-02 "no zombies after background jobs" "'ps' not installed"
fi

# ---- REQ-BG-02 / REQ-BG-04: own process group, stdin from /dev/null ---------------

if command -v ps >/dev/null 2>&1; then
    check_stdin REQ-BG-02 "a background job runs in its own process group" \
        "sleep 1 &\nsh -c 'ps -o pgid= --ppid \$PPID | sort -u | wc -l'\n" "2" 0 "[1] "
fi
check_stdin REQ-BG-04 "a background cat cannot steal the shell's input" 'cat &\necho next\n' "next" 0 "[1] "
check_stdin REQ-BG-04 "an explicit < overrides /dev/null" \
    "echo hi > $T/bgin\ncat < $T/bgin > $T/bgout &\nsleep 0.4\ncat $T/bgout\n" "hi" 0 "[1] "
check_stdin REQ-BG-04 "a background pipeline works" \
    "echo x | cat > $T/bgp &\nsleep 0.4\ncat $T/bgp\n" "x" 0 "[1] "
check_stdin REQ-BG-04 "a background builtin runs in a child" 'cd / &\npwd\n' "$(pwd -P)" 0 "[1] "

# ---- REQ-BG-03: completion notices ------------------------------------------------

check_stdin REQ-BG-03 "Done notice with the command line" \
    'sleep 0.2 &\nsleep 0.6\n' "" 0 "[1] Done  sleep 0.2"
check_stdin REQ-BG-03 "Exit N notice for a failing job" \
    "sh -c 'exit 3' &\nsleep 0.5\n" "" 0 "[1] Exit 3  sh -c 'exit 3'"
out="$(printf 'sleep 0.2 &\nsleep 0.6\necho after\n' | "$MISH" 2>&1)"
pos_done="${out%%\[1\] Done*}"; pos_after="${out%%after*}"
if [[ "$out" == *"[1] Done  sleep 0.2"* && ${#pos_done} -lt ${#pos_after} ]]; then
    report REQ-BG-03 "the notice is printed before the next command runs" 0
else
    report REQ-BG-03 "the notice is printed before the next command runs" 1 "output was [$out]"
fi
out="$(printf 'sleep 0.1 &\nsleep 0.4\nsleep 0.1 &\nsleep 0.4\n' | "$MISH" 2>&1 >/dev/null)"
if [[ "$out" == *"[1] Done  sleep 0.1"*"[1] Done  sleep 0.1"* ]]; then
    report REQ-BG-03 "the id is released and reused after the notice" 0
else
    report REQ-BG-03 "the id is released and reused after the notice" 1 "stderr was [$out]"
fi

# ---- REQ-JOB-01 / REQ-BI-05: jobs -------------------------------------------------

check_stdin REQ-JOB-01 "jobs lists a running job" 'sleep 1 &\njobs\n' "[1] Running  sleep 1" 0 "[1] "
check_stdin REQ-JOB-01 "jobs lists several jobs in id order" \
    'sleep 1 &\nsleep 1 &\njobs\n' $'[1] Running  sleep 1\n[2] Running  sleep 1' 0 "[2] "
check_stdin REQ-JOB-01 "jobs with no jobs prints nothing" 'jobs\n' "" 0
check_stdin REQ-JOB-01 "finished jobs are not listed" 'sleep 0.1 &\nsleep 0.5\njobs\n' "" 0 "Done"
check_stdin REQ-JOB-01 "the command line has no trailing &" 'sleep 1 | cat &\njobs\n' "[1] Running  sleep 1 | cat" 0 "[1] "
check_stdin REQ-JOB-01 "the smallest free id is reused" \
    'sleep 0.1 &\nsleep 0.5\nsleep 1 &\njobs\n' "[1] Running  sleep 1" 0 "Done"
check_stdin REQ-BI-05 "jobs works inside a pipeline" 'sleep 1 &\njobs | cat\n' "[1] Running  sleep 1" 0 "[1] "
check_stdin REQ-BI-07 "jobs honors redirections" \
    "sleep 1 &\njobs > $T/jobs.out\ncat $T/jobs.out\n" "[1] Running  sleep 1" 0 "[1] "

# ---- REQ-JOB-02: bounded table ------------------------------------------------------

many=""; for ((i = 0; i < 65; i++)); do many+="sleep 2 &\n"; done
check_stdin REQ-JOB-02 "the 65th job is rejected with status 1" "$many" "" 1 "too many background jobs"
many64=""; for ((i = 0; i < 64; i++)); do many64+="sleep 2 &\n"; done
check_stdin REQ-JOB-02 "64 jobs fit" "$many64" "" 0 "[64] "

# ---- REQ-SIG-03: children get default signal handling -------------------------------

# SigCgt is the mask of caught signals; bit N-1 is signal N. grep catches SIGSEGV on its own,
# so only the signals mish itself handles are checked: SIGINT (bit 1) and SIGCHLD (bit 16).
caught_mask() { # caught_mask TEXT -> hex mask of the "SigCgt:" line
    local line; line="$(grep -a 'SigCgt:' <<<"$1" | head -n1 | tr -d '\r')"
    echo "${line##*$'\t'}"
}
out="$("$MISH" -c 'grep SigCgt /proc/self/status' 2>/dev/null)"; mask="$(caught_mask "$out")"
if [[ "$mask" =~ ^[0-9a-f]+$ ]] && (( (16#$mask & 0x10002) == 0 )); then
    report REQ-SIG-03 "a child does not inherit the SIGINT/SIGCHLD handlers (non-interactive)" 0
else
    report REQ-SIG-03 "a child does not inherit the SIGINT/SIGCHLD handlers (non-interactive)" 1 "SigCgt mask was [$mask]"
fi

# ---- interactive behaviour through a pseudo-terminal -----------------------------------

pty_run() { # pty_run FEEDER -> PTY_OUT, PTY_RC, PTY_MS
    local feeder="$1" t0 t1
    t0=$(now_ns)
    "$feeder" | ${TIMEOUT[@]+"${TIMEOUT[@]}"} script -qec "$MISH" /dev/null >"$TMPDIR_CASES/pty.out" 2>&1
    PTY_RC="${PIPESTATUS[1]}"
    t1=$(now_ns); PTY_MS=$(( (t1 - t0) / 1000000 ))
    PTY_OUT="$(tr -d '\r' <"$TMPDIR_CASES/pty.out")"
}
CTRL_C=$'\003'; CTRL_D=$'\004'

feed_fg_interrupt()  { sleep 0.6; printf 'sleep 5\n'; sleep 0.8; printf '%s' "$CTRL_C"; sleep 0.8; printf '%s' "$CTRL_D"; }
feed_idle_interrupt(){ sleep 0.6; printf 'abc'; sleep 0.4; printf '%s' "$CTRL_C"; sleep 0.4; printf 'echo ok\n'; sleep 0.5; printf '%s' "$CTRL_D"; }
feed_bg_survives()   { sleep 0.6; printf 'sleep 4 &\n'; sleep 0.5; printf 'sleep 5\n'; sleep 0.8; printf '%s' "$CTRL_C"; sleep 0.6; printf 'jobs\n'; sleep 0.5; printf '%s' "$CTRL_D"; }
feed_async_notice()  { sleep 0.6; printf 'sleep 0.3 &\n'; sleep 1.2; printf '%s' "$CTRL_D"; }
feed_child_handlers(){ sleep 0.6; printf 'grep SigCgt /proc/self/status\n'; sleep 0.6; printf '%s' "$CTRL_D"; }

if command -v script >/dev/null 2>&1; then
    pty_run feed_fg_interrupt
    prompts="$(grep -o 'mish> ' <<<"$PTY_OUT" | wc -l)"
    if [[ "$PTY_RC" == 130 && "$PTY_MS" -lt 4500 && "$prompts" -ge 2 ]]; then
        report REQ-SIG-01 "Ctrl+C kills the foreground child (130), mish survives and reprompts" 0
    else
        report REQ-SIG-01 "Ctrl+C kills the foreground child (130), mish survives and reprompts" 1 \
            "rc=$PTY_RC elapsed=${PTY_MS}ms prompts=$prompts output=[$PTY_OUT]"
    fi

    pty_run feed_idle_interrupt
    if [[ "$PTY_RC" == 0 && "$PTY_OUT" == *$'\nok'* && "$PTY_OUT" != *"not found"* ]]; then
        report REQ-SIG-01 "Ctrl+C at the prompt discards the line and keeps mish alive" 0
    else
        report REQ-SIG-01 "Ctrl+C at the prompt discards the line and keeps mish alive" 1 \
            "rc=$PTY_RC output=[$PTY_OUT]"
    fi

    pty_run feed_bg_survives
    if [[ "$PTY_OUT" == *"[1] Running  sleep 4"* ]]; then
        report REQ-BG-02 "a background job survives the Ctrl+C aimed at the foreground" 0
    else
        report REQ-BG-02 "a background job survives the Ctrl+C aimed at the foreground" 1 \
            "rc=$PTY_RC output=[$PTY_OUT]"
    fi

    pty_run feed_async_notice
    if [[ "$PTY_OUT" == *"[1] Done  sleep 0.3"* && "$PTY_RC" == 0 ]]; then
        report REQ-BG-03 "an idle prompt shows the Done notice without waiting for Enter" 0
    else
        report REQ-BG-03 "an idle prompt shows the Done notice without waiting for Enter" 1 \
            "rc=$PTY_RC output=[$PTY_OUT]"
    fi

    pty_run feed_child_handlers
    mask="$(caught_mask "$PTY_OUT")"
    if [[ "$mask" =~ ^[0-9a-f]+$ ]] && (( (16#$mask & 0x10002) == 0 )); then
        report REQ-SIG-03 "a child does not inherit the handlers of the interactive shell" 0
    else
        report REQ-SIG-03 "a child does not inherit the handlers of the interactive shell" 1 \
            "SigCgt mask was [$mask], output=[$PTY_OUT]"
    fi
else
    for t in "REQ-SIG-01|Ctrl+C kills the foreground child" "REQ-SIG-01|Ctrl+C at the prompt" \
             "REQ-BG-02|background job survives Ctrl+C" "REQ-BG-03|idle prompt Done notice" \
             "REQ-SIG-03|child signal handlers (interactive)"; do
        skip "${t%%|*}" "${t#*|}" "'script' not installed"
    done
fi
