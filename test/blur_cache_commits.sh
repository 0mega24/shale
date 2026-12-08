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
TOP_PID=""
WIN_PID=""
AWAY_PID=""

cleanup() {
	[ -n "$WIN_PID" ] && kill "$WIN_PID" 2>/dev/null
	[ -n "$AWAY_PID" ] && kill "$AWAY_PID" 2>/dev/null
	[ -n "$LAYER_PID" ] && kill "$LAYER_PID" 2>/dev/null
	[ -n "$TOP_PID" ] && kill "$TOP_PID" 2>/dev/null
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
# An open animation that still runs ends at its old box and undoes the arrangement move.
"$SHALEC_BIN" config animation.profile none || fail "config animation.profile none failed"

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

# The top surface's exclusive zone moves the bottom surface; its exit moves it back (shale-45q).
# A new surface dirties the cache by itself, so only the exit proves the move does.
TOP_LOG="$XDG_RUNTIME_DIR/top.log"
SHALE_LAYER_LAYER=top "$LAYER_SHELL_CLIENT_BIN" >"$TOP_LOG" 2>&1 &
TOP_PID=$!
wait_until "top layer client never mapped" 10 grep -q '^mapped$' "$TOP_LOG"
wait_until "blur cache never rendered after the top surface mapped" 5 cache_clean
now=$(blur_field background_rebuilds)
kill "$TOP_PID" 2>/dev/null
TOP_PID=""
rebuilt() { [ "$(blur_field background_rebuilds)" -gt "$now" ]; }
wait_until "a bottom surface moved by an exclusive zone did not rebuild the blur cache" 5 rebuilt

exec 3>&-
kill "$LAYER_PID" 2>/dev/null
LAYER_PID=""

# A blur node under a hidden desktop is not visible and must not count (bd shale-9nc.9).
perf_blur_active() { "$SHALEC_BIN" query --perf | sed -n 's/.*"blur_nodes_active":\([0-9]*\).*/\1/p'; }
blur_windows() { "$SHALEC_BIN" query --blur | grep -o '"kind":"window"' | wc -l; }
blur_counts_are() { [ "$(perf_blur_active)" -eq "$1" ] && [ "$(blur_windows)" -eq "$2" ]; }
"$SHALEC_BIN" monitor -d blur-a blur-b || fail "monitor -d blur-a blur-b failed"
"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled true failed"
"$SHALEC_BIN" rule -a blur-probe blur=on || fail "rule -a blur-probe failed"
SHALE_HEADLESS_APP_ID=blur-probe "$HEADLESS_CLIENT_BIN" >"$XDG_RUNTIME_DIR/win.log" 2>&1 &
WIN_PID=$!
wait_for_mapped_client "$XDG_RUNTIME_DIR/win.log" || fail "blurred window never mapped"
wait_until "a window on the focused desktop should count one blur node" 5 blur_counts_are 1 1
"$SHALEC_BIN" desktop -f blur-b || fail "desktop -f blur-b failed"
wait_until "a window on a hidden desktop counts as visible blur" 5 blur_counts_are 0 0
# A rule maps this window straight onto the hidden desktop.
"$SHALEC_BIN" rule -a blur-away blur=on desktop=blur-a || fail "rule -a blur-away failed"
SHALE_HEADLESS_APP_ID=blur-away "$HEADLESS_CLIENT_BIN" >"$XDG_RUNTIME_DIR/away.log" 2>&1 &
AWAY_PID=$!
wait_for_mapped_client "$XDG_RUNTIME_DIR/away.log" || fail "window for the hidden desktop never mapped"
blur_counts_are 0 0 ||
	fail "a window mapped on a hidden desktop counts as visible blur: active=$(perf_blur_active)"
kill "$WIN_PID" "$AWAY_PID" 2>/dev/null
WIN_PID=""
AWAY_PID=""
shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish blur_cache_commits
