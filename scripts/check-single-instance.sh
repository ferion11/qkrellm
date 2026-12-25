#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs the real binary twice (offscreen, in a private runtime directory, so a qkrellm in use
# is not involved): the second must exit 0 with a message; singleInstance=false and
# --exit-after-first-paint start next to a running one (ctest app.single_instance).
#   scripts/check-single-instance.sh BINARY
set -euo pipefail
binary=${1:?usage: check-single-instance.sh BINARY}
tmp=$(mktemp -d "${TMPDIR:-/tmp}/qk-single.XXXXXX")
pids=()
cleanup() {
    for pid in "${pids[@]}"; do kill "$pid" 2>/dev/null || true; done
    rm -rf "$tmp"
}
trap cleanup EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
mkdir -m 700 "$tmp/run"
export QT_QPA_PLATFORM=offscreen XDG_RUNTIME_DIR="$tmp/run" XDG_CONFIG_HOME="$tmp/cfg" XDG_STATE_HOME="$tmp/state"

"$binary" 2>"$tmp/first.err" & pids+=($!)
for _ in $(seq 100); do [[ -S "$tmp/run/qkrellm-offscreen.sock" ]] && break; sleep 0.1; done
[[ -S "$tmp/run/qkrellm-offscreen.sock" ]] || fail "the first instance did not start"

timeout 10 "$binary" 2>"$tmp/second.err" || fail "the second launch must exit 0 (got $?)"
grep -q "already running" "$tmp/second.err" || fail "no message: $(cat "$tmp/second.err")"
kill -0 "${pids[0]}" || fail "the first instance ended"

timeout 10 "$binary" --exit-after-first-paint | grep -q '^first-paint-ms=' ||
    fail "--exit-after-first-paint must always run"

printf '[General]\nconfigVersion=2\nsingleInstance=false\n' > "$tmp/several.conf"
"$binary" --config "$tmp/several.conf" 2>"$tmp/third.err" & pids+=($!)
sleep 1
kill -0 "${pids[1]}" 2>/dev/null || fail "singleInstance=false must allow several: $(cat "$tmp/third.err")"

# Killed (no cleanup): the next launch starts normally.
kill -9 "${pids[0]}"; wait "${pids[0]}" 2>/dev/null || true
"$binary" 2>"$tmp/fourth.err" & pids+=($!)
sleep 1
kill -0 "${pids[2]}" 2>/dev/null || fail "after a crash the next launch must start: $(cat "$tmp/fourth.err")"
echo "ok: single instance"
