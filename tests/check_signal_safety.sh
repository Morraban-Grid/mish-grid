#!/usr/bin/env bash
# Static audit of signal handlers (NFR-SIG-01, task T-072).
#
# 1. Every function installed through sigaction() must be one of the known flag-setting handlers
#    (or SIG_DFL / SIG_IGN).
# 2. Those handlers may only assign to a volatile sig_atomic_t: no function call at all,
#    which excludes printf, malloc, free and any list manipulation by construction.
# 3. signal() is forbidden (its semantics differ between systems); sigaction() only.

set -u
cd "$(dirname "${BASH_SOURCE[0]}")/.." || exit 1

errors=0
fail() { echo "ERROR: $*" >&2; errors=$((errors + 1)); }

KNOWN_HANDLERS="on_sigint on_sigchld"

# 1. Handlers installed anywhere in src/.
while read -r handler; do
    case " $KNOWN_HANDLERS SIG_DFL SIG_IGN " in
        *" $handler "*) ;;
        *) fail "sa_handler is set to '$handler', which is not an audited handler" ;;
    esac
done < <(grep -hoE 'sa_handler[[:space:]]*=[[:space:]]*[A-Za-z_]+' src/*.c | sed -E 's/.*=[[:space:]]*//')

# 2. Handler bodies: no calls.
for h in $KNOWN_HANDLERS; do
    body="$(awk -v h="$h" '
        $0 ~ "^static void " h "\\(" { on = 1; next }
        on && /^}/ { on = 0 }
        on { print }
    ' src/*.c)"
    if [[ -z "$body" ]]; then
        fail "handler $h not found"
        continue
    fi
    # Drop the `(void)signo;` idiom, then look for identifier( = a call.
    calls="$(grep -vE '^\s*\(void\)' <<<"$body" | grep -oE '[A-Za-z_][A-Za-z0-9_]*[[:space:]]*\(' || true)"
    [[ -n "$calls" ]] && fail "handler $h calls a function: $(tr '\n' ' ' <<<"$calls")"
    grep -qE '^\s*[a-z_]+ = 1;' <<<"$body" || fail "handler $h does not just set a flag"
done

# The flags must be volatile sig_atomic_t.
for flag in sigint_received child_exited; do
    grep -qE "static volatile sig_atomic_t $flag;" src/signals.c || fail "flag $flag is not 'static volatile sig_atomic_t'"
done

# 3. No signal() calls.
if grep -nE '(^|[^a-z_])signal[[:space:]]*\(' src/*.c | grep -v 'signals_'; then
    fail "signal() is used; use sigaction()"
fi

if [[ "$errors" -ne 0 ]]; then
    echo "signal-safety: $errors problem(s)" >&2
    exit 1
fi
echo "signal-safety: handlers [$KNOWN_HANDLERS] only set volatile sig_atomic_t flags; no signal() calls"
