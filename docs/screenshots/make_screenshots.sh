#!/usr/bin/env bash
# Regenerate docs/img/*.png from REAL sessions of mish (task T-076).
#
#   docs/screenshots/make_screenshots.sh            all screenshots
#   docs/screenshots/make_screenshots.sh jobs tests only the named ones
#
# Each interactive session drives the actual binary through a pseudo-terminal (util-linux
# `script`): keystrokes are typed with pauses, the terminal echoes them, and the raw
# transcript is saved to docs/screenshots/transcripts/<name>.txt. render.py only draws that
# text into a terminal-style window. Requires: script, python3 with Pillow, DejaVu Sans Mono.
#
# Needs a built ./mish (make). Uses /tmp/mish-demo as a scratch directory.

set -u
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1

MISH="${MISH:-./mish}"
DEMO=/tmp/mish-demo
TRANSCRIPTS=docs/screenshots/transcripts
IMG=docs/img
CTRL_C=$'\003'

[[ -x "$MISH" ]] || { echo "build first: make" >&2; exit 1; }
command -v script >/dev/null || { echo "util-linux 'script' is required" >&2; exit 1; }
mkdir -p "$TRANSCRIPTS" "$IMG" "$DEMO"

say() { printf '%s\n' "$1"; sleep "${2:-0.55}"; } # type a command line, then give mish time to answer
ctrl_c() { printf '%s' "$CTRL_C"; sleep "${1:-0.6}"; }

reset_demo() {
    rm -f /tmp/mish-demo/greeting.txt /tmp/mish-demo/shout.txt
    printf 'hello from mish\nand a second line\n' >/tmp/mish-demo/greeting.txt
}

feed_basics() {
    sleep 0.6
    say 'cd /tmp/mish-demo'
    say 'pwd'
    say 'echo "hello from mish" > greeting.txt'
    say 'echo and a second line >> greeting.txt'
    say 'cat < greeting.txt'
    say 'no_such_command'
    say 'cd /does/not/exist'
    say 'echo "unclosed'
    say 'exit 3' 0.4
}

feed_pipelines() {
    sleep 0.6
    say 'cd /tmp/mish-demo'
    say 'printf "apple\nbanana\ncherry\n" | grep an | wc -l'
    say 'printf "b\na\nc\n" | sort | tr a-z A-Z'
    say 'cat < greeting.txt | tr a-z A-Z > shout.txt'
    say 'cat shout.txt'
    say 'ls /proc/self/fd | cat'
    say 'yes | head -n 3'
    say 'echo "a | b" | cat'
    say 'ls | | cat'
    say 'exit' 0.4
}

feed_jobs() {
    sleep 0.6
    say 'sleep 8 &'
    say 'sleep 9 &'
    say 'jobs'
    say 'sleep 1 &' 0.4
    sleep 1.7 # the Done notice appears by itself, without pressing Enter
    say 'jobs'
    say 'exit' 0.4
}

feed_signals() {
    sleep 0.6
    say 'sleep 9 &'
    say 'sleep 20' 1.0
    ctrl_c 0.7
    printf 'echo this half-typed line is discarded'; sleep 0.5
    ctrl_c 0.5
    say 'jobs'
    say 'echo mish is still alive'
    say 'exit' 0.4
}

feed_environment() {
    sleep 0.6
    say 'export GREETING="hello from the environment"'
    say "sh -c 'echo \$GREETING'"
    say 'export A=1 B=2'
    say 'export | grep -E "^(A|B|GREETING)="'
    say 'unset GREETING'
    say "sh -c 'echo \"[\${GREETING-unset}]\"'"
    say 'export 1bad=x'
    say 'export PATH=/nonexistent'
    say 'ls'
    say 'exit' 0.4
}

capture() { # capture NAME TITLE FEEDER
    local name="$1" title="$2" feeder="$3"
    reset_demo
    "$feeder" | timeout 60 script -qec "$MISH" "$TRANSCRIPTS/$name.raw" >/dev/null 2>&1
    # Drop only script's own "Script started/done" banners; everything else is mish's session as captured.
    tr -d '\r' <"$TRANSCRIPTS/$name.raw" | grep -v -E '^Script (started|done) on ' >"$TRANSCRIPTS/$name.txt"
    rm -f "$TRANSCRIPTS/$name.raw"
    python3 docs/screenshots/render.py "$TRANSCRIPTS/$name.txt" "$IMG/$name.png" "$title"
    echo "wrote $IMG/$name.png"
}

capture_tests() {
    local name=tests
    {
        echo '$ make unit trace audit 2>&1 | grep -E "^(builtins|lexer|parser|jobs|signals|traceability|signal-safety)"'
        make unit trace audit 2>&1 | grep -E '^(builtins|lexer|parser|jobs|signals|traceability|signal-safety)'
        echo
        echo '$ MISH=./mish-san tests/run_tests.sh | tail -n 12'
        MISH=./mish-san tests/run_tests.sh 2>&1 | tail -n 12
    } >"$TRANSCRIPTS/$name.txt"
    python3 docs/screenshots/render.py "$TRANSCRIPTS/$name.txt" "$IMG/$name.png" "mish-grid: test suite under ASan + UBSan"
    echo "wrote $IMG/$name.png"
}

selected() { # selected NAME ARGS...
    local n="$1"; shift
    [[ $# -eq 0 ]] && return 0
    local a; for a in "$@"; do [[ "$a" == "$n" ]] && return 0; done
    return 1
}

selected basics "$@" && capture basics "mish: commands, builtins and redirections" feed_basics
selected pipelines "$@" && capture pipelines "mish: pipelines" feed_pipelines
selected jobs "$@" && capture jobs "mish: background jobs" feed_jobs
selected signals "$@" && capture signals "mish: Ctrl+C" feed_signals
selected environment "$@" && capture environment "mish: export and unset" feed_environment
if selected tests "$@"; then
    [[ -x ./mish-san ]] || { echo "build the sanitizer binary first: make san" >&2; exit 1; }
    capture_tests
fi

rm -f /tmp/mish-demo/greeting.txt /tmp/mish-demo/shout.txt
rmdir /tmp/mish-demo 2>/dev/null || true
