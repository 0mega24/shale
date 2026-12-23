#!/bin/sh
# Reads the frame and blur counters. A bottom-layer commit without damage must not rebuild the blur
# cache; a new buffer must rebuild it once (bd shale-9nc.16). New content in a tiled window must reuse
# the cache (bd shale-tzy.1.21).
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
FAILURES=0
. "$SCRIPT_DIR/../support/lib.sh"

shale_env
LAYER_LOG="$XDG_RUNTIME_DIR/layer.log"
STEP_FIFO="$XDG_RUNTIME_DIR/step"
WIN_FIFO="$XDG_RUNTIME_DIR/win-step"
LAYER_PID=""
TOP_PID=""
WIN_PID=""
AWAY_PID=""
BELOW_PID=""

cleanup() {
	[ -n "$BELOW_PID" ] && kill "$BELOW_PID" 2>/dev/null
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

# Both from one answer: the cache is off while a new layer surface moves the tiled window, and a cache
# that is off is not dirty.
cache_clean() {
	"$SHALEC_BIN" query --blur | grep -q '"background_cache":true,"background_dirty":false'
}

shale_start WLR_RENDERER_FORCE_SOFTWARE=1 "$SHALE_BIN"

mkfifo "$STEP_FIFO" "$WIN_FIFO"
# The cache is on only while a blur node reads it, so a blurred tiled window comes first.
perf_field() { "$SHALEC_BIN" query --perf | sed -n "s/.*\"$1\":\([0-9]*\).*/\1/p"; }
perf_blur_active() { perf_field blur_nodes_active; }
blur_windows() { "$SHALEC_BIN" query --blur | grep -o '"kind":"window"' | wc -l; }
blur_counts_are() { [ "$(perf_blur_active)" -eq "$1" ] && [ "$(blur_windows)" -eq "$2" ]; }
workspaces 'workspace("blur-a", {"any"}) workspace("blur-b", {"any"})'
"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled true failed"
"$SHALEC_BIN" rule -a blur-probe blur=on || fail "rule -a blur-probe failed"
# 1276x716 fills the tile inside its 2 px border, so shale does not crop it.
SHALE_HEADLESS_APP_ID=blur-probe SHALE_HEADLESS_BENCHMARK=1 SHALE_HEADLESS_BENCH_SIZE=1276x716 \
	"$HEADLESS_CLIENT_BIN" <"$WIN_FIFO" >"$XDG_RUNTIME_DIR/win.log" 2>&1 &
WIN_PID=$!
exec 4>"$WIN_FIFO"
wait_for_mapped_client "$XDG_RUNTIME_DIR/win.log" || fail "blurred window never mapped"
wait_until "a window on the focused subspace should count one blur node" 5 blur_counts_are 1 1

settled() {
	settled_frames=$(perf_field frames)
	sleep 0.2
	[ "$(perf_field frames)" -eq "$settled_frames" ]
}
# draw <desc> <fd> <log> <full>: the client on <fd> draws 20 frames, each with a damage of 8x16 or
# of its full size. Sets DAMAGE, REBUILDS, CACHED and LIVE to what the 20 frames add.
draw() {
	wait_until "$1: the compositor never became idle" 5 settled || exit 1
	DAMAGE=$(perf_field damage_px) REBUILDS=$(blur_field background_rebuilds)
	CACHED=$(blur_field cached) LIVE=$(blur_field live)
	drawn=$(($(grep -c '^frames done' "$3") + 1))
	echo "frames 20 $4" >&"$2"
	wait_until "$1: the client never drew its frames" 10 count_matches "$3" '^frames done' "$drawn"
	DAMAGE=$(($(perf_field damage_px) - DAMAGE))
	REBUILDS=$(($(blur_field background_rebuilds) - REBUILDS))
	CACHED=$(($(blur_field cached) - CACHED)) LIVE=$(($(blur_field live) - LIVE))
	echo "$1: 20 frames, damage_px=$DAMAGE rebuilds=$REBUILDS cached=$CACHED live=$LIVE"
}
draw "small damage in a tiled window" 4 "$XDG_RUNTIME_DIR/win.log" 0
[ "$CACHED" -ge 20 ] && [ "$LIVE" -eq 0 ] && [ "$REBUILDS" -eq 0 ] ||
	fail "new content in a tiled window did not reuse the blur cache"
[ "$DAMAGE" -eq $((20 * 8 * 16)) ] || fail "small damage in a tiled window repainted $DAMAGE px"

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

# A full-output bottom surface, as a desktop shell has. SceneFX rebuilds the whole cache for any
# damage, so under a window that reads the cache both cases repaint 921600 px in each frame.
wait_until "the compositor never became idle" 5 settled || exit 1
now=$(blur_field background_rebuilds)
SHALE_LAYER_LAYER=bottom SHALE_LAYER_FRAMES=1 "$LAYER_SHELL_CLIENT_BIN" \
	<"$STEP_FIFO" >"$LAYER_LOG" 2>&1 &
LAYER_PID=$!
exec 3>"$STEP_FIFO"
wait_until "full-output layer client never mapped" 10 grep -q '^mapped$' "$LAYER_LOG"
wait_until "a new bottom surface did not rebuild the blur cache" 5 rebuilt
for full in 0 1; do
	draw "bottom layer under the window, full damage $full" 3 "$LAYER_LOG" "$full"
	[ "$REBUILDS" -ge 1 ] || fail "new content in a bottom layer did not rebuild the blur cache"
	[ "$LIVE" -eq 0 ] || fail "new content in a bottom layer made the tiled window blur live"
done

# While no blur node reads the cache it is off, and a small damage stays small (bd shale-04bn). In the
# first frame that needs it again, it is rendered again.
blur_back() {
	draw "$1" 3 "$LAYER_LOG" 0
	[ "$REBUILDS" -eq 0 ] || fail "$1: rebuilt the unused blur cache $REBUILDS time(s)"
	[ "$DAMAGE" -eq $((20 * 8 * 16)) ] || fail "$1: repainted $DAMAGE px"
	REBUILDS=$(blur_field background_rebuilds)
	shift
	"$SHALEC_BIN" "$@" || fail "$* failed"
	wait_until "$*: the compositor never became idle" 5 settled || exit 1
	REBUILDS=$(($(blur_field background_rebuilds) - REBUILDS))
	[ "$REBUILDS" -eq 1 ] || fail "$*: rebuilt the blur cache $REBUILDS time(s), not once"
}
"$SHALEC_BIN" config blur.enabled false || fail "config blur.enabled false failed"
blur_back "bottom layer without blur" config blur.enabled true
# A floating window blurs live only over another window.
win=$("$SHALEC_BIN" query -N -n focused)
"$SHALEC_BIN" node -t floating || fail "node -t floating failed"
SHALE_HEADLESS_APP_ID=blur-below "$HEADLESS_CLIENT_BIN" >"$XDG_RUNTIME_DIR/below.log" 2>&1 &
BELOW_PID=$!
wait_for_mapped_client "$XDG_RUNTIME_DIR/below.log" || fail "the window below never mapped"
blur_back "bottom layer beside a live blur" node "$win" -t tiled
"$SHALEC_BIN" node "$win" -t floating || fail "node -t floating failed"
"$SHALEC_BIN" rule -a shale-layer-smoke blur=on blur_xray=on || fail "rule -a shale-layer-smoke failed"
draw "bottom layer with a blur of its own" 3 "$LAYER_LOG" 0
[ "$REBUILDS" -ge 1 ] || fail "the blur of a layer surface did not turn the blur cache on"

wait_until "the compositor never became idle" 5 settled || exit 1
exec 3>&-
kill "$LAYER_PID" 2>/dev/null
LAYER_PID=""

# A blur node under a hidden subspace is not visible and must not count (bd shale-9nc.9).
"$SHALEC_BIN" subspace -f blur-b || fail "subspace -f blur-b failed"
wait_until "a window on a hidden subspace counts as visible blur" 5 blur_counts_are 0 0
# A rule maps this window straight onto the hidden subspace.
"$SHALEC_BIN" rule -a blur-away blur=on workspace=blur-a || fail "rule -a blur-away failed"
SHALE_HEADLESS_APP_ID=blur-away "$HEADLESS_CLIENT_BIN" >"$XDG_RUNTIME_DIR/away.log" 2>&1 &
AWAY_PID=$!
wait_for_mapped_client "$XDG_RUNTIME_DIR/away.log" || fail "window for the hidden subspace never mapped"
blur_counts_are 0 0 ||
	fail "a window mapped on a hidden subspace counts as visible blur: active=$(perf_blur_active)"
kill "$WIN_PID" "$AWAY_PID" "$BELOW_PID" 2>/dev/null
WIN_PID=""
BELOW_PID=""
AWAY_PID=""
shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish blur_cache_commits
