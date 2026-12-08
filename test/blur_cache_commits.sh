#!/bin/sh
# A bottom-layer commit without damage must not rebuild the blur cache; a new buffer must
# rebuild it once (bd shale-9nc.16).
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
FAILURES=0
. "$SCRIPT_DIR/contract/lib.sh"

shale_env
LAYER_LOG="$XDG_RUNTIME_DIR/layer.log"
STEP_FIFO="$XDG_RUNTIME_DIR/step"
LAYER_PID=""

cleanup() {
	[ -n "$LAYER_PID" ] && kill "$LAYER_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

blur_field() {
	"$SHALEC_BIN" query --blur | sed -n "s/.*\"$1\":\([a-z0-9]*\).*/\1/p"
}

cache_clean() {
	[ "$(blur_field background_dirty)" = false ]
}

shale_start WLR_RENDERER_FORCE_SOFTWARE=1 "$SHALE_BIN"

mkfifo "$STEP_FIFO"
SHALE_LAYER_LAYER=bottom SHALE_LAYER_EMPTY_COMMITS=50 "$LAYER_SHELL_CLIENT_BIN" <"$STEP_FIFO" >"$LAYER_LOG" 2>&1 &
LAYER_PID=$!
exec 3>"$STEP_FIFO"
wait_until "layer-shell client never mapped" 10 grep -q '^mapped$' "$LAYER_LOG" || {
	cat "$LAYER_LOG" "$SHALE_LOG" >&2
	exit 1
}
wait_until "blur cache never rendered after map" 5 cache_clean
base=$(blur_field background_rebuilds)

echo >&3
wait_until "client never finished the empty commits" 10 grep -q '^empty-done$' "$LAYER_LOG"
cache_clean || fail "50 empty commits marked the blur cache dirty"
now=$(blur_field background_rebuilds)
[ "$now" -eq "$base" ] || fail "50 empty commits rebuilt the blur cache $((now - base)) time(s)"

echo >&3
wait_until "client never committed the new buffer" 10 grep -q '^buffer-done$' "$LAYER_LOG"
wait_until "blur cache never rendered after the new buffer" 5 cache_clean
now=$(blur_field background_rebuilds)
[ "$now" -eq $((base + 1)) ] ||
	fail "a new buffer should rebuild the blur cache once, got $((now - base))"

exec 3>&-
kill "$LAYER_PID" 2>/dev/null
LAYER_PID=""
shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish blur_cache_commits
