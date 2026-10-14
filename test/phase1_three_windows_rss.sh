#!/bin/sh
# Phase 1 exit-test evidence (.wiki/archive/docs/roadmap.md): "Compositor stays under
# 200 MB RSS with three windows open" (a regression guard against the v1
# baseline of ~91 MB RSS under GLES2/Mesa, recorded in
# .wiki/archive/docs/archive/phase-audit-v1.md, not a new target).
#
# Boots a real headless shale, maps three real xdg-shell clients
# concurrently and leaves them mapped (unlike
# test/phase2_open_close_rss.sh, which is Phase 2's open/close-cycle
# churn test), then samples shale's own RSS from /proc/<pid>/smaps.
#
# Not wired as a pass/fail meson test on its own threshold beyond the
# 200 MB exit bar -- run directly:
#
#   test/phase1_three_windows_rss.sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
SHALE_BIN=${SHALE_BIN:-"$SCRIPT_DIR/../build/src/shale"}
CLIENT_BIN=${CLIENT_BIN:-"$SCRIPT_DIR/../build/test/headless_client"}
WINDOWS=${WINDOWS:-3}
RSS_LIMIT_KB=${RSS_LIMIT_KB:-204800}

for bin in "$SHALE_BIN" "$CLIENT_BIN"; do
	if [ ! -x "$bin" ]; then
		echo "missing executable: $bin (run: meson compile -C build)" >&2
		exit 1
	fi
done

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
SHALE_PID=""
CLIENT_PIDS=""

cleanup() {
	for p in $CLIENT_PIDS; do
		kill "$p" 2>/dev/null
	done
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

WLR_BACKENDS=headless WLR_RENDERER=gles2 WLR_LIBINPUT_NO_DEVICES=1 \
	"$SHALE_BIN" >"$SHALE_LOG" 2>&1 &
SHALE_PID=$!

i=0
while [ ! -S "$SOCKET" ]; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		echo "shale never created $SOCKET" >&2
		cat "$SHALE_LOG" >&2
		exit 1
	fi
	sleep 0.1
done

rss_kb() {
	awk '/^Rss:/ { sum += $2 } END { print sum + 0 }' "/proc/$SHALE_PID/smaps"
}

before=$(rss_kb)
echo "shale pid $SHALE_PID, RSS before any window: ${before} kB"

n=1
while [ "$n" -le "$WINDOWS" ]; do
	clientlog="$XDG_RUNTIME_DIR/client-$n.log"
	SHALE_HEADLESS_APP_ID="ThreeWindowRss$n" "$CLIENT_BIN" >"$clientlog" 2>&1 &
	cpid=$!
	CLIENT_PIDS="$CLIENT_PIDS $cpid"
	j=0
	while ! grep -q mapped "$clientlog" 2>/dev/null; do
		j=$((j + 1))
		if [ "$j" -gt 50 ]; then
			echo "window $n: headless_client never reported mapped" >&2
			cat "$clientlog" >&2
			exit 1
		fi
		sleep 0.05
	done
	echo "window $n mapped (pid $cpid)"
	n=$((n + 1))
done

# All three windows stay mapped (not closed) -- this is the "with three
# windows open" measurement, distinct from Phase 2's open/close-churn test.
sleep 0.5

after=$(rss_kb)
delta=$((after - before))
echo "shale RSS with ${WINDOWS} windows open: ${after} kB (delta from empty: ${delta} kB)"

if [ "$after" -gt "$RSS_LIMIT_KB" ]; then
	echo "FAIL: RSS ${after} kB exceeds ${RSS_LIMIT_KB} kB (200 MB) threshold" >&2
	exit 1
fi

echo "PASS: RSS ${after} kB within 200 MB threshold with ${WINDOWS} windows open"
