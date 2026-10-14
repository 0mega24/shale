#!/bin/sh
# Generic RSS/CPU sampler for .wiki/archive/docs/perf-plan-2026-07-29.md Open Item 3
# (sway / swayfx / bspwm+picom / shale numeric baseline). Deliberately
# compositor-agnostic -- it samples a PID by name, not by IPC, so the same
# script works unmodified across all four targets instead of needing a
# separate harness per compositor.
#
# Usage: run this *while* the target compositor (and, for bspwm, picom) is
# already up and you are mid-workload. It does not launch anything itself.
#
#   test/baseline_sample.sh LABEL PROCESS_NAME [DURATION_S] [INTERVAL_S]
#
# Example, run from another TTY/SSH session during a shale daily-drive:
#   test/baseline_sample.sh shale-idle shale 60 2
#   test/baseline_sample.sh shale-active shale 120 2   # while opening/closing windows
#
# For bspwm+picom, sample both processes and add their RSS by hand -- picom
# is a separate compositor process on X11, unlike the Wayland targets where
# effects live in the same process being sampled.
set -eu

if [ "$#" -lt 2 ]; then
	echo "usage: $0 LABEL PROCESS_NAME [DURATION_S] [INTERVAL_S]" >&2
	exit 2
fi

LABEL=$1
PROC_NAME=$2
DURATION=${3:-60}
INTERVAL=${4:-2}

PID=$(pgrep -x "$PROC_NAME" | head -n1)
if [ -z "$PID" ]; then
	echo "no running process named '$PROC_NAME' found" >&2
	exit 1
fi

OUT_DIR=${BASELINE_OUT_DIR:-.}
OUT_FILE="$OUT_DIR/baseline-$LABEL-$(date +%Y%m%d-%H%M%S).csv"
echo "sampling pid $PID ($PROC_NAME) for ${DURATION}s every ${INTERVAL}s -> $OUT_FILE"

echo "timestamp,rss_kb,cpu_pct" >"$OUT_FILE"

elapsed=0
while [ "$elapsed" -lt "$DURATION" ]; do
	if [ ! -d "/proc/$PID" ]; then
		echo "pid $PID exited early, stopping" >&2
		break
	fi
	rss_kb=$(awk '/VmRSS/ {print $2}' "/proc/$PID/status" 2>/dev/null || echo 0)
	cpu_pct=$(ps -o %cpu= -p "$PID" 2>/dev/null | tr -d ' ' || echo 0)
	printf '%s,%s,%s\n' "$(date -Iseconds)" "$rss_kb" "$cpu_pct" >>"$OUT_FILE"
	sleep "$INTERVAL"
	elapsed=$((elapsed + INTERVAL))
done

echo "done. summary:"
awk -F, 'NR>1 {rss_sum+=$2; rss_n++; if($2>rss_max)rss_max=$2; cpu_sum+=$3; cpu_n++}
	END {
		if (rss_n) printf "  RSS avg=%.0fKB max=%.0fKB\n", rss_sum/rss_n, rss_max;
		if (cpu_n) printf "  CPU avg=%.1f%%\n", cpu_sum/cpu_n;
	}' "$OUT_FILE"
