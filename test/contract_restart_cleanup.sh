#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
FAILURES=0
. "$SCRIPT_DIR/contract/lib.sh"

fail() {
	echo "FAIL: $1" >&2
	[ -n "${SHALE_LOG:-}" ] && [ -f "$SHALE_LOG" ] && cat "$SHALE_LOG" >&2
	exit 1
}

XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_RUNTIME_DIR
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
CHILD_PID_FILE="$XDG_RUNTIME_DIR/startup-child.pid"
SHALE_PID=""

cleanup() {
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	if [ -f "$CHILD_PID_FILE" ]; then
		child_pid=$(cat "$CHILD_PID_FILE")
		[ -n "$child_pid" ] && kill "$child_pid" 2>/dev/null
	fi
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

startup="sleep 30 & echo \$! > '$CHILD_PID_FILE'; exit 0"
WLR_BACKENDS=headless WLR_RENDERER=gles2 WLR_LIBINPUT_NO_DEVICES=1 \
	"$SHALE_BIN" -s "$startup" >"$SHALE_LOG" 2>&1 &
SHALE_PID=$!

i=0
while [ ! -S "$SOCKET" ]; do
	i=$((i + 1))
	[ "$i" -le 100 ] || fail "shale never created $SOCKET"
	sleep 0.1
done

i=0
while [ ! -s "$CHILD_PID_FILE" ]; do
	i=$((i + 1))
	[ "$i" -le 100 ] || fail "startup child pid was not written"
	sleep 0.1
done

child_pid=$(cat "$CHILD_PID_FILE")
kill -0 "$child_pid" 2>/dev/null || fail "startup child was not running before wm -R"

"$SHALEC_BIN" wm -R || fail "wm -R failed"

i=0
came_back=0
while [ "$i" -lt 100 ]; do
	if "$SHALEC_BIN" wm -g >/dev/null 2>&1; then
		came_back=1
		break
	fi
	i=$((i + 1))
	sleep 0.1
done
[ "$came_back" -eq 1 ] || fail "shale never came back after wm -R"

i=0
while kill -0 "$child_pid" 2>/dev/null; do
	i=$((i + 1))
	[ "$i" -le 100 ] || fail "startup child survived wm -R"
	sleep 0.1
done

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""
echo "contract_restart_cleanup: all checks passed"
