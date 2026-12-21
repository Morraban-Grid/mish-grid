#!/usr/bin/env bash
# Acceptance test runner for mish.
#
# Usage: MISH=./mish tests/run_tests.sh
#
# Every case is tagged with the REQ-* ID it verifies (see specs/requirements.md).
# Cases live in tests/cases/*.sh, which are sourced and call `check` / `check_stdin`.

set -u

MISH="${MISH:-./mish}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 1

if [[ ! -x "$MISH" ]]; then
    echo "run_tests: binary '$MISH' not found or not executable (run 'make' first)" >&2
    exit 1
fi

PASS=0
FAIL=0
SKIP=0

# A hung mish (e.g. a pipe end left open) must fail a case, not block the whole suite.
TIMEOUT=()
if command -v timeout >/dev/null 2>&1; then
    TIMEOUT=(timeout -k 1 20)
fi
TMPDIR_CASES="$(mktemp -d)"
trap 'rm -rf "$TMPDIR_CASES"' EXIT

# Scratch directory for case files; cases use "$T" for paths they create.
T="$TMPDIR_CASES/work"
mkdir -p "$T"
export T ROOT

# report REQ_ID DESCRIPTION OK(0/1) [DETAILS]
report() {
    local req="$1" desc="$2" ok="$3" details="${4:-}"
    if [[ "$ok" -eq 0 ]]; then
        PASS=$((PASS + 1))
        printf 'PASS  %-14s %s\n' "$req" "$desc"
    else
        FAIL=$((FAIL + 1))
        printf 'FAIL  %-14s %s\n' "$req" "$desc"
        [[ -n "$details" ]] && printf '%s\n' "$details" | sed 's/^/        /'
    fi
}

# skip REQ DESCRIPTION REASON
skip() {
    SKIP=$((SKIP + 1))
    printf 'SKIP  %-14s %s (%s)\n' "$1" "$2" "$3"
}

# compare REQ DESC ACTUAL_OUT ACTUAL_ERR ACTUAL_STATUS EXP_OUT EXP_STATUS [ERR_SUBSTRING]
compare() {
    local req="$1" desc="$2" out="$3" err="$4" status="$5" exp_out="$6" exp_status="$7" exp_err="${8:-}"
    local details="" bad=0
    if [[ "$out" != "$exp_out" ]]; then
        bad=1; details+="stdout: expected [$exp_out] got [$out]"$'\n'
    fi
    if [[ "$status" != "$exp_status" ]]; then
        bad=1; details+="status: expected $exp_status got $status"$'\n'
    fi
    # Safety net for every case: a sanitizer report means a memory or UB bug, whatever the output says.
    if [[ "$err" == *"Sanitizer"* || "$err" == *"runtime error:"* ]]; then
        bad=1; details+="stderr contains a sanitizer report: $err"$'\n'
    fi
    if [[ -n "$exp_err" && "$err" != *"$exp_err"* ]]; then
        bad=1; details+="stderr: expected to contain [$exp_err] got [$err]"$'\n'
    fi
    report "$req" "$desc" "$bad" "$details"
}

# check REQ DESC COMMAND EXPECTED_STDOUT EXPECTED_STATUS [STDERR_SUBSTRING]
# Runs: mish -c COMMAND
check() {
    local req="$1" desc="$2" cmd="$3" exp_out="$4" exp_status="$5" exp_err="${6:-}"
    local out err status
    out="$(${TIMEOUT[@]+"${TIMEOUT[@]}"} "$MISH" -c "$cmd" 2>"$TMPDIR_CASES/err")"; status=$?
    err="$(cat "$TMPDIR_CASES/err")"
    compare "$req" "$desc" "$out" "$err" "$status" "$exp_out" "$exp_status" "$exp_err"
}

# check_stdin REQ DESC INPUT EXPECTED_STDOUT EXPECTED_STATUS [STDERR_SUBSTRING]
# Runs: printf INPUT | mish
check_stdin() {
    local req="$1" desc="$2" input="$3" exp_out="$4" exp_status="$5" exp_err="${6:-}"
    local out err status
    out="$(printf '%b' "$input" | ${TIMEOUT[@]+"${TIMEOUT[@]}"} "$MISH" 2>"$TMPDIR_CASES/err")"; status=$?
    err="$(cat "$TMPDIR_CASES/err")"
    compare "$req" "$desc" "$out" "$err" "$status" "$exp_out" "$exp_status" "$exp_err"
}

# Load every case file in a stable order (override with CASES='tests/cases/60_*.sh').
shopt -s nullglob
# shellcheck disable=SC2086
for f in ${CASES:-tests/cases/*.sh}; do
    # shellcheck disable=SC1090
    source "$f"
done

echo
echo "Summary: $PASS passed, $FAIL failed, $SKIP skipped"
[[ "$FAIL" -eq 0 ]]
