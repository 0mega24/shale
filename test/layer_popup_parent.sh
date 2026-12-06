#!/bin/sh
# Regression: an xdg_popup with a NULL parent passed to
# zwlr_layer_surface_v1.get_popup must not crash shale (bd shale-bf9.15).
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
FAILURES=0
. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
LAYER_LOG="$XDG_RUNTIME_DIR/layer.log"
SHALE_PID=""
LAYER_PID=""

cleanup() {
	[ -n "$LAYER_PID" ] && kill "$LAYER_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

shale_start WLR_RENDERER_FORCE_SOFTWARE=1 "$SHALE_BIN"

SHALE_LAYER_NULL_PARENT_POPUP=1 "$LAYER_SHELL_CLIENT_BIN" >"$LAYER_LOG" 2>&1 &
LAYER_PID=$!
# Stop early if shale died; the check below reports it.
wait_until "layer client never mapped" 10 sh -c 'grep -q "^mapped\$" "$1" || ! kill -0 "$2"' _ "$LAYER_LOG" "$SHALE_PID"
# A crash after the popup maps is a time effect: nothing observable says it is safe.
sleep 0.3

if ! kill -0 "$SHALE_PID" 2>/dev/null; then
	wait "$SHALE_PID"
	echo "shale exited (status $?) after a NULL-parent layer popup" >&2
	cat "$SHALE_LOG" "$LAYER_LOG" >&2
	SHALE_PID=""
	exit 1
fi
"$SHALEC_BIN" query -M >/dev/null || {
	echo "shale IPC dead after layer popup" >&2
	exit 1
}
shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""
[ "$FAILURES" -eq 0 ] || exit 1
echo "layer_popup_parent: ok"
