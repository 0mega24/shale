#!/bin/sh
# Phase 2 exit-test evidence (.wiki/archive/docs/roadmap.md): "100 open/close cycles: RSS
# growth under 10 MB." Not wired into `meson test` (it's a manual smoke, not
# a pass/fail contract check) -- run directly:
#
#   test/phase2_open_close_rss.sh
#
# Boots a real headless shale, maps and unmaps a real xdg-shell client 100
# times over the real tree insert/remove path, then compares shale's own
# RSS before and after via /proc.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
SHALE_BIN=${SHALE_BIN:-"$SCRIPT_DIR/../build/src/shale"}
CLIENT_BIN=${CLIENT_BIN:-"$SCRIPT_DIR/../build/test/headless_client"}
CYCLES=${CYCLES:-100}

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

cleanup() {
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
echo "shale pid $SHALE_PID, RSS before: ${before} kB"

n=1
while [ "$n" -le "$CYCLES" ]; do
	clientlog="$XDG_RUNTIME_DIR/client-$n.log"
	"$CLIENT_BIN" >"$clientlog" 2>&1 &
	cpid=$!
	j=0
	while ! grep -q mapped "$clientlog" 2>/dev/null; do
		j=$((j + 1))
		if [ "$j" -gt 50 ]; then
			echo "cycle $n: headless_client never reported mapped" >&2
			cat "$clientlog" >&2
			kill "$cpid" 2>/dev/null
			exit 1
		fi
		sleep 0.05
	done
	kill "$cpid" 2>/dev/null
	wait "$cpid" 2>/dev/null
	n=$((n + 1))
done

# Let the compositor process the last client's disconnect/unmap before
# sampling.
sleep 0.5

after=$(rss_kb)
delta=$((after - before))
echo "shale RSS after ${CYCLES} open/close cycles: ${after} kB (delta: ${delta} kB)"

if [ "$delta" -gt 10240 ]; then
	echo "FAIL: RSS growth ${delta} kB exceeds 10 MB threshold" >&2
	exit 1
fi

echo "PASS: RSS growth ${delta} kB within 10 MB threshold"
