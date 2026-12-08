#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
FAILURES=0
. "$SCRIPT_DIR/contract/lib.sh"

shale_env
LAYER_LOG="$XDG_RUNTIME_DIR/layer.log"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"

LAYER_PID=""
LAYER_PID2=""
CLIENT_PID=""

cleanup() {
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$LAYER_PID" ] && kill "$LAYER_PID" 2>/dev/null
	[ -n "$LAYER_PID2" ] && kill "$LAYER_PID2" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

shale_start WLR_RENDERER_FORCE_SOFTWARE=1 "$SHALE_BIN"

"$LAYER_SHELL_CLIENT_BIN" >"$LAYER_LOG" 2>&1 &
LAYER_PID=$!
wait_until "layer-shell client never mapped" 10 grep -q '^mapped$' "$LAYER_LOG" || {
	cat "$LAYER_LOG" >&2
	cat "$SHALE_LOG" >&2
	exit 1
}

"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"

has_node() {
	[ -n "$("$SHALEC_BIN" query -N 2>/dev/null)" ]
}
wait_until "xdg client never appeared in query -N" 5 has_node
wait_until "layer exclusive zone should reserve top 32px" 5 focused_has '"rectangle":{"x":0,"y":32,"width":1280,"height":688}'

tree=$("$SHALEC_BIN" query -T -n focused)
case "$tree" in
	*'"rectangle":{"x":0,"y":32,"width":1280,"height":688}'*) ;;
	*) fail "layer exclusive zone should reserve top 32px, got '$tree'" ;;
esac

# Fullscreen must cover the whole output, including a layer-shell exclusive
# zone (e.g. a bar) -- not just the usable area tiled/monocle layout uses.
"$SHALEC_BIN" node -t fullscreen || fail "node -t fullscreen failed"
tree=$("$SHALEC_BIN" query -T -n focused)
case "$tree" in
	*'"rectangle":{"x":0,"y":0,"width":1280,"height":720}'*) ;;
	*) fail "fullscreen should cover the full output over the layer exclusive zone, got '$tree'" ;;
esac

"$SHALEC_BIN" node -t tiled || fail "node -t tiled (restore after fullscreen) failed"
tree=$("$SHALEC_BIN" query -T -n focused)
case "$tree" in
	*'"rectangle":{"x":0,"y":32,"width":1280,"height":688}'*) ;;
	*) fail "leaving fullscreen should restore the usable-area rectangle, got '$tree'" ;;
esac

kill "$LAYER_PID" 2>/dev/null
LAYER_PID=""
wait_until "usable area should restore after layer client exits" 5 focused_has '"rectangle":{"x":0,"y":0,"width":1280,"height":720}'
tree=$("$SHALEC_BIN" query -T -n focused)
case "$tree" in
	*'"rectangle":{"x":0,"y":0,"width":1280,"height":720}'*) ;;
	*) fail "usable area should restore after layer client exits, got '$tree'" ;;
esac

kill "$CLIENT_PID" 2>/dev/null
CLIENT_PID=""
shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

rm -rf "$XDG_RUNTIME_DIR"
shale_env
SHALE_LOG="$XDG_RUNTIME_DIR/shale-multi.log"
LAYER_LOG="$XDG_RUNTIME_DIR/layer-multi.log"
CLIENT_LOG="$XDG_RUNTIME_DIR/client-multi.log"

shale_start SHALE_HEADLESS_EXTRA_OUTPUTS=1 WLR_RENDERER_FORCE_SOFTWARE=1 "$SHALE_BIN"

out=$("$SHALEC_BIN" query -M)
mon_count=$(printf '%s\n' "$out" | grep -c .)
[ "$mon_count" -eq 2 ] || fail "layer-shell multi-output expected 2 monitors, got $mon_count: $out"

SHALE_LAYER_OUTPUT_INDEX=1 "$LAYER_SHELL_CLIENT_BIN" >"$LAYER_LOG" 2>&1 &
LAYER_PID2=$!
wait_until "multi-output layer-shell client never mapped" 10 grep -q '^mapped$' "$LAYER_LOG" || {
	cat "$LAYER_LOG" >&2
	cat "$SHALE_LOG" >&2
	exit 1
}

"$SHALEC_BIN" rule -a LayerMultiProbe monitor=next follow=on ||
	fail "rule -a LayerMultiProbe monitor=next follow=on failed"
SHALE_HEADLESS_APP_ID=LayerMultiProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"
tree=$("$SHALEC_BIN" query -T -n focused)
case "$tree" in
	*'"rectangle":{"x":1280,"y":32,"width":1280,"height":688}'*'"app_id":"LayerMultiProbe"'*) ;;
	*) fail "layer exclusive zone should apply to second output only, got '$tree'" ;;
esac

# Regression: an xdg_popup with a NULL parent passed to
# zwlr_layer_surface_v1.get_popup must not crash shale (bd shale-bf9.15).
POPUP_LOG="$XDG_RUNTIME_DIR/layer-popup.log"
SHALE_LAYER_NULL_PARENT_POPUP=1 "$LAYER_SHELL_CLIENT_BIN" >"$POPUP_LOG" 2>&1 &
LAYER_PID=$!
# Stop early if shale died; the check below reports it.
wait_until "layer client never mapped" 10 sh -c 'grep -q "^mapped\$" "$1" || ! kill -0 "$2"' _ "$POPUP_LOG" "$SHALE_PID"
# A crash after the popup maps is a time effect: nothing observable says it is safe.
sleep 0.3

if ! kill -0 "$SHALE_PID" 2>/dev/null; then
	wait "$SHALE_PID"
	echo "shale exited (status $?) after a NULL-parent layer popup" >&2
	cat "$SHALE_LOG" "$POPUP_LOG" >&2
	SHALE_PID=""
	exit 1
fi
"$SHALEC_BIN" query -M >/dev/null || {
	echo "shale IPC dead after layer popup" >&2
	exit 1
}

kill "$LAYER_PID" 2>/dev/null
LAYER_PID=""
shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

# A bottom-layer surface rebuilds the blur cache once it maps. A fresh session keeps the other
# clients out of the count. Recommits (no new buffer) are stepped from a file: one line per step.
rm -rf "$XDG_RUNTIME_DIR"
shale_env
SHALE_LOG="$XDG_RUNTIME_DIR/shale-bottom.log"
BOTTOM_LOG="$XDG_RUNTIME_DIR/layer-bottom.log"
STEPS="$XDG_RUNTIME_DIR/layer-bottom-steps"
shale_start WLR_RENDERER_FORCE_SOFTWARE=1 "$SHALE_BIN"
# Sums the counters over outputs, so the check does not depend on which output the client takes.
blur_rebuilds() {
	"$SHALEC_BIN" query --blur | grep -o '"background_rebuilds":[0-9]*' |
		awk -F: '{ sum += $2 } END { print sum }'
}
# An unknown layer name is refused (the client exits 1; a client that ignores it would hang).
rc=0
SHALE_LAYER_LAYER=bogus timeout 5 "$LAYER_SHELL_CLIENT_BIN" >/dev/null 2>&1 || rc=$?
[ "$rc" -eq 1 ] || fail "SHALE_LAYER_LAYER=bogus should exit 1, got status $rc"
base=$(blur_rebuilds)
printf '\n\n' >"$STEPS"
SHALE_LAYER_LAYER=bottom SHALE_LAYER_EMPTY_COMMITS=3 "$LAYER_SHELL_CLIENT_BIN" <"$STEPS" \
	>"$BOTTOM_LOG" 2>&1 &
LAYER_PID=$!
wait_until "bottom-layer client never committed its buffer" 10 grep -q '^buffer-done$' "$BOTTOM_LOG" || {
	cat "$BOTTOM_LOG" >&2
	exit 1
}
rebuilt() {
	[ "$(blur_rebuilds)" -gt "$base" ]
}
wait_until "bottom-layer surface should rebuild the blur cache" 5 rebuilt
kill "$LAYER_PID" 2>/dev/null
LAYER_PID=""

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish layer_shell_smoke
