#!/bin/sh
set -u

SHALE_BIN=${SHALE_BIN:-./build/src/shale}
SHALEC_BIN=${SHALEC_BIN:-./build/shalec/shalec}
DISPLAY_NUM=${SHALE_XEPHYR_DISPLAY:-:101}
HOST_DISPLAY=${DISPLAY:-:0}

command -v Xephyr >/dev/null 2>&1 || {
	echo "Xephyr is required" >&2
	exit 77
}
command -v xdotool >/dev/null 2>&1 || {
	echo "xdotool is required" >&2
	exit 77
}

TMPDIR=$(mktemp -d)
MARKER=$TMPDIR/binding-fired
XLOG=$TMPDIR/xephyr.log
SLOG=$TMPDIR/shale.log

XEPHYR_PID=
SHALE_PID=

cleanup() {
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	[ -n "$XEPHYR_PID" ] && kill "$XEPHYR_PID" 2>/dev/null
	rm -rf "$TMPDIR"
}
trap cleanup EXIT INT TERM

env DISPLAY="$HOST_DISPLAY" Xephyr "$DISPLAY_NUM" -screen 1280x800 -resizeable -noreset -ac >"$XLOG" 2>&1 &
XEPHYR_PID=$!

i=0
while ! env DISPLAY="$HOST_DISPLAY" xdotool search --name "Xephyr.*$DISPLAY_NUM" >/dev/null 2>&1; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		echo "Xephyr window did not appear" >&2
		cat "$XLOG" >&2
		exit 1
	fi
	sleep 0.1
done

WIN=$(env DISPLAY="$HOST_DISPLAY" xdotool search --name "Xephyr.*$DISPLAY_NUM" | head -n 1)

export XDG_RUNTIME_DIR=$TMPDIR/runtime
mkdir -p "$XDG_RUNTIME_DIR"

env DISPLAY="$DISPLAY_NUM" WLR_BACKENDS=x11 WLR_X11_OUTPUTS=1 WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 \
	"$SHALE_BIN" >"$SLOG" 2>&1 &
SHALE_PID=$!

i=0
while [ ! -S "$XDG_RUNTIME_DIR/shale-socket" ]; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		echo "Shale IPC socket did not appear" >&2
		cat "$SLOG" >&2
		exit 1
	fi
	sleep 0.1
done

"$SHALEC_BIN" wm --bind "Return" -- sh -c "touch '$MARKER'"

env DISPLAY="$HOST_DISPLAY" xdotool windowactivate "$WIN"
sleep 0.2
env DISPLAY="$HOST_DISPLAY" xdotool mousemove --window "$WIN" 100 100 click 1
sleep 0.2
env DISPLAY="$DISPLAY_NUM" xdotool key Return

i=0
while [ ! -e "$MARKER" ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		echo "binding marker was not created" >&2
		cat "$SLOG" >&2
		exit 1
	fi
	sleep 0.1
done

"$SHALEC_BIN" wm -q
echo "phase4_xephyr_smoke: binding fired"
