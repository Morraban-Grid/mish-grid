# Environment builtins: REQ-BI-06 (sourced by tests/run_tests.sh)
#
# mish does not expand $NAME itself, so the effect is observed through the commands it runs:
# `sh -c 'echo "[${NAME-unset}]"'` prints the value, or "unset" when the variable is absent.
# Names are prefixed MISH_TEST_ to stay clear of the real environment.

# Input helper: a line that prints a variable as seen by a child process.
show() { printf "sh -c 'echo \"[\${%s-unset}]\"'\\\\n" "$1"; }

# Baseline: the variable is really absent.
check_stdin REQ-BI-06 "baseline: the test variable does not exist" "$(show MISH_TEST_A)" "[unset]" 0

# ---- export NAME=value ---------------------------------------------------------------------

check_stdin REQ-BI-06 "export is inherited by later commands" \
    "export MISH_TEST_A=bar\\n$(show MISH_TEST_A)" "[bar]" 0
check_stdin REQ-BI-06 "export overwrites an existing value" \
    "export MISH_TEST_A=1\\nexport MISH_TEST_A=2\\n$(show MISH_TEST_A)" "[2]" 0
check_stdin REQ-BI-06 "export takes several assignments" \
    "export MISH_TEST_A=1 MISH_TEST_B=2\\n$(show MISH_TEST_A)$(show MISH_TEST_B)" $'[1]\n[2]' 0
check_stdin REQ-BI-06 "a quoted value keeps its spaces" \
    "export MISH_TEST_A=\"hello   world\"\\n$(show MISH_TEST_A)" "[hello   world]" 0
check_stdin REQ-BI-06 "an empty value is a set variable" \
    "export MISH_TEST_A=\\n$(show MISH_TEST_A)" "[]" 0
check_stdin REQ-BI-06 "a value may contain =" \
    "export MISH_TEST_A=x=y\\n$(show MISH_TEST_A)" "[x=y]" 0
check_stdin REQ-BI-06 "the variable lasts for the whole session" \
    "export MISH_TEST_A=keep\\ntrue\\nsh -c 'exit 0'\\n$(show MISH_TEST_A)" "[keep]" 0
check REQ-BI-06 "export succeeds with status 0" 'export MISH_TEST_A=1' "" 0

# export NAME without a value changes nothing.
out="$(printf 'export MISH_TEST_INH\n%b' "$(show MISH_TEST_INH)" | MISH_TEST_INH=pre "$MISH" 2>"$TMPDIR_CASES/err")"; st=$?
compare REQ-BI-06 "export NAME keeps an inherited value" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "[pre]" 0
check_stdin REQ-BI-06 "export NAME does not create a variable" \
    "export MISH_TEST_NEVER\\n$(show MISH_TEST_NEVER)" "[unset]" 0

# ---- invalid identifiers ----------------------------------------------------------------------

check REQ-BI-06 "a digit-led name is rejected" 'export 1BAD=x' "" 1 "'1BAD=x': not a valid identifier"
check REQ-BI-06 "a name with a dash is rejected" 'export A-B=x' "" 1 "not a valid identifier"
check REQ-BI-06 "an empty name is rejected" 'export =x' "" 1 "not a valid identifier"
check_stdin REQ-BI-06 "valid arguments around an invalid one are still applied" \
    "export MISH_TEST_A=1 9bad=2 MISH_TEST_B=3\\n$(show MISH_TEST_A)$(show MISH_TEST_B)" $'[1]\n[3]' 0 "not a valid identifier"
check REQ-BI-06 "the status of a mixed export is 1" 'export MISH_TEST_A=1 9bad=2' "" 1 "not a valid identifier"

# ---- unset ------------------------------------------------------------------------------------

check_stdin REQ-BI-06 "unset removes an exported variable" \
    "export MISH_TEST_A=1\\nunset MISH_TEST_A\\n$(show MISH_TEST_A)" "[unset]" 0
out="$(printf 'unset MISH_TEST_INH\n%b' "$(show MISH_TEST_INH)" | MISH_TEST_INH=pre "$MISH" 2>"$TMPDIR_CASES/err")"; st=$?
compare REQ-BI-06 "unset removes an inherited variable" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "[unset]" 0
check_stdin REQ-BI-06 "unset takes several names" \
    "export MISH_TEST_A=1 MISH_TEST_B=2\\nunset MISH_TEST_A MISH_TEST_B\\n$(show MISH_TEST_A)$(show MISH_TEST_B)" $'[unset]\n[unset]' 0
check REQ-BI-06 "unset of an unknown name is fine" 'unset MISH_TEST_DOES_NOT_EXIST' "" 0
check REQ-BI-06 "unset with no arguments is fine" 'unset' "" 0
check REQ-BI-06 "unset rejects NAME=value" 'unset MISH_TEST_A=1' "" 1 "'MISH_TEST_A=1': not a valid identifier"
check REQ-BI-06 "unset rejects a digit-led name" 'unset 1x' "" 1 "not a valid identifier"
check_stdin REQ-BI-06 "unset still handles the valid names around an invalid one" \
    "export MISH_TEST_A=1\\nunset 1x MISH_TEST_A\\n$(show MISH_TEST_A)" "[unset]" 0 "not a valid identifier"

# ---- listing ---------------------------------------------------------------------------------------

out="$(env -i MISH_TEST_B=2 MISH_TEST_A=1 MISH_TEST_A0=0 "$MISH" -c export 2>"$TMPDIR_CASES/err")"; st=$?
compare REQ-BI-06 "export alone lists the environment sorted by name" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" \
    $'MISH_TEST_A=1\nMISH_TEST_A0=0\nMISH_TEST_B=2' 0
out="$(env -i MISH_TEST_R=listed "$MISH" -c "export > $T/envlist" 2>"$TMPDIR_CASES/err"; cat "$T/envlist")"; st=$?
compare REQ-BI-06 "the listing honors redirections" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "MISH_TEST_R=listed" 0
out="$(env -i "$MISH" -c export 2>"$TMPDIR_CASES/err")"; st=$?
compare REQ-BI-06 "an empty environment lists nothing" "$out" "$(cat "$TMPDIR_CASES/err")" "$st" "" 0
check_stdin REQ-BI-06 "a new export shows up in the listing" \
    "export MISH_TEST_L=fresh\\nexport > $T/envlist2\\ngrep -c ^MISH_TEST_L=fresh\\\$ $T/envlist2\\n" "1" 0

# ---- where they run -----------------------------------------------------------------------------------

check_stdin REQ-BI-06 "in a pipeline export acts on a child, not on the shell" \
    "export MISH_TEST_A=1 | cat\\n$(show MISH_TEST_A)" "[unset]" 0
check_stdin REQ-BI-06 "in the background export acts on a child, not on the shell" \
    "export MISH_TEST_A=1 &\\nsleep 0.2\\n$(show MISH_TEST_A)" "[unset]" 0 "[1] "
check_stdin REQ-BI-06 "unset in a pipeline does not touch the shell" \
    "export MISH_TEST_A=1\\nunset MISH_TEST_A | cat\\n$(show MISH_TEST_A)" "[1]" 0
check REQ-BI-06 "a failed redirection skips the builtin" 'export MISH_TEST_A=1 > /no/such/dir/f' "" 1 "/no/such/dir/f"
check_stdin REQ-BI-06 "a skipped export leaves no variable behind" \
    "export MISH_TEST_A=1 > /no/such/dir/f\\n$(show MISH_TEST_A)" "[unset]" 0 "/no/such/dir/f"

# ---- the environment really steers mish's own commands ----------------------------------------------------------

mkdir -p "$T/envbin"
printf '#!/bin/sh\necho from-exported-path\n' > "$T/envbin/envtool"
chmod 755 "$T/envbin/envtool"
check_stdin REQ-BI-06 "an exported PATH is used to find commands" \
    "export PATH=$T/envbin\\nenvtool\\n" "from-exported-path" 0
check_stdin REQ-BI-06 "an exported PATH without the command gives 127" \
    "export PATH=/nonexistent\\nls\\n" "" 127 "command not found"
check_stdin REQ-BI-06 "cd uses an exported HOME" \
    "export HOME=$T\\ncd\\npwd\\n" "$(cd "$T" && pwd -P)" 0
