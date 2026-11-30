#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Measures startup, idle private memory (plus RSS/PSS for information) and idle CPU of a qkrellm binary and compares with the budget.
#
#   benchmarks/measure.sh [--check] [--runs N] [--seconds N] [--binary PATH] [--config FILE]
#
# Defaults: release build at /tmp/qkrellm/build/release/src/app/qkrellm, 3 runs of a 10 s
# idle window, QT_QPA_PLATFORM=offscreen unless already set (xcb adds ~0.5 MiB private).
# Each run starts a fresh process. Idle CPU of the same binary varies by up to ~0.7 permille
# between runs (CPU frequency, other load), so the median is reported and checked, with the
# min-max spread; memory is checked at its maximum, startup is the best of 5 launches.
# --config FILE passes `--config FILE` to the binary (default: none, i.e. default settings).
# Results are appended to /tmp/qkrellm/bench/results.tsv. With --check, exit 1 on any overrun.
set -euo pipefail

repo=$(cd "$(dirname "$0")/.." && pwd)
out=${QKRELLM_OUT:-/tmp/qkrellm}
binary="$out/build/release/src/app/qkrellm"
seconds=10
runs=3
check=0
args=()
while (( $# )); do
    case "$1" in
        --check) check=1 ;;
        --seconds) seconds=$2; shift ;;
        --runs) runs=$2; shift ;;
        --binary) binary=$2; shift ;;
        --config) args=(--config "$2"); shift ;;
        *) echo "unknown option $1" >&2; exit 2 ;;
    esac
    shift
done

# shellcheck source=budget.env
source "$repo/benchmarks/budget.env"
export QT_QPA_PLATFORM=${QT_QPA_PLATFORM:-offscreen}
# Measure the default configuration, whatever ~/.config/qkrellm/qkrellm.conf says (an empty
# XDG_CONFIG_HOME works for any binary, also ones older than the --config option).
export XDG_CONFIG_HOME="$out/bench/empty-xdg"
export XDG_STATE_HOME="$out/bench/empty-xdg/state" # do not move the user's saved window
(( runs >= 1 )) || { echo "--runs must be >= 1" >&2; exit 2; }
[[ -x "$binary" ]] || { echo "binary not found: $binary (build the 'release' preset)" >&2; exit 2; }
mkdir -p "$out/bench" "$XDG_CONFIG_HOME"

# 1) Startup: best of 5 runs.
startup=999999
for _ in 1 2 3 4 5; do
    ms=$("$binary" "${args[@]}" --exit-after-first-paint | sed -n 's/^first-paint-ms=//p')
    (( ms >= 0 && ms < startup )) && startup=$ms
done

# 2) Idle memory + CPU over the window, once per run (fresh process each time).
# CPU time in ns from the scheduler (exact), not /proc/<pid>/stat clock ticks (10 ms
# granularity: over 30 s a whole 1 permille is only 3 ticks, so rounding hid overruns).
cpus=() privates=() psss=() rsss=()
for (( run = 1; run <= runs; run++ )); do
    "$binary" "${args[@]}" & pid=$!
    trap 'kill $pid 2>/dev/null || true' EXIT
    sleep 2  # settle
    t0=$(awk '{print $1}' "/proc/$pid/schedstat")
    sleep "$seconds"
    t1=$(awk '{print $1}' "/proc/$pid/schedstat")
    rsss+=("$(awk '/^VmRSS:/ {print $2}' "/proc/$pid/status")")
    privates+=("$(awk '/^Private_Dirty:/ {print $2}' "/proc/$pid/smaps_rollup")")
    psss+=("$(awk '/^Pss:/ {print $2}' "/proc/$pid/smaps_rollup")")
    kill "$pid"; wait "$pid" 2>/dev/null || true
    trap - EXIT
    cpus+=("$(awk -v a="$t0" -v b="$t1" -v s="$seconds" 'BEGIN { printf "%.2f", (b - a) / (s * 1e6) }')")
done

# median / min / max of a list of numbers
stat_of() { printf '%s\n' "${@:2}" | sort -g | awk -v w="$1" '
    { v[NR] = $1 }
    END { if (w == "min") print v[1]; else if (w == "max") print v[NR];
          else print (NR % 2 ? v[(NR + 1) / 2] : (v[NR / 2] + v[NR / 2 + 1]) / 2) }'; }
cpu_permille=$(printf "%.2f" "$(stat_of median "${cpus[@]}")")
cpu_min=$(stat_of min "${cpus[@]}")
cpu_max=$(stat_of max "${cpus[@]}")
private=$(stat_of max "${privates[@]}")
private_median=$(stat_of median "${privates[@]}")
pss=$(stat_of median "${psss[@]}")
rss=$(stat_of median "${rsss[@]}")

printf "startup_ms=%s private_kb=%s pss_kb=%s rss_kb=%s cpu_permille=%s (min %s max %s, %s runs x %s s) platform=%s\n" \
    "$startup" "$private" "$pss" "$rss" "$cpu_permille" "$cpu_min" "$cpu_max" "$runs" "$seconds" \
    "$QT_QPA_PLATFORM"
(( runs > 1 )) && echo "  per run: cpu_permille=${cpus[*]} private_kb=${privates[*]} (median ${private_median})"
tsv="$out/bench/results.tsv"
[[ -f "$tsv" ]] ||
    printf "date\tcommit\tstartup_ms\tprivate_kb\tpss_kb\trss_kb\tcpu_permille\tcpu_min\tcpu_max\truns\tseconds\tplatform\n" >"$tsv"
printf "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n" "$(date -Is)" \
    "$(git -C "$repo" rev-parse --short HEAD 2>/dev/null || echo -)" \
    "$startup" "$private" "$pss" "$rss" "$cpu_permille" "$cpu_min" "$cpu_max" "$runs" "$seconds" \
    "$QT_QPA_PLATFORM" >>"$tsv"

status=0
if (( check )); then
    (( startup <= QK_BUDGET_STARTUP_MS )) || { echo "OVER BUDGET: startup ${startup} ms > ${QK_BUDGET_STARTUP_MS}" >&2; status=1; }
    (( private <= QK_BUDGET_PRIVATE_KB )) || { echo "OVER BUDGET: private (max) ${private} kB > ${QK_BUDGET_PRIVATE_KB}" >&2; status=1; }
    awk -v c="$cpu_permille" -v b="$QK_BUDGET_CPU_PERMILLE" 'BEGIN { exit !(c <= b) }' ||
        { echo "OVER BUDGET: cpu median ${cpu_permille}‰ > ${QK_BUDGET_CPU_PERMILLE}" >&2; status=1; }
    (( status == 0 )) && echo "budget: OK"
fi
exit $status
