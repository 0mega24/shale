#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
FAILURES=0
. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
LAYER_LOG="$XDG_RUNTIME_DIR/layer.log"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"

SHALE_PID=""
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

WLR_BACKENDS=headless WLR_RENDERER_FORCE_SOFTWARE=1 WLR_LIBINPUT_NO_DEVICES=1 \
	"$SHALE_BIN" >"$SHALE_LOG" 2>&1 &
SHALE_PID=$!

i=0
while [ ! -S "$SOCKET" ]; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		fail "shale never created $SOCKET"
		cat "$SHALE_LOG" >&2
		exit 1
	fi
	sleep 0.1
done

"$LAYER_SHELL_CLIENT_BIN" >"$LAYER_LOG" 2>&1 &
LAYER_PID=$!
i=0
while ! grep -q '^mapped$' "$LAYER_LOG"; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		fail "layer-shell client never mapped"
		cat "$LAYER_LOG" >&2
		cat "$SHALE_LOG" >&2
		exit 1
	fi
	sleep 0.1
done

"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"

i=0
while [ "$("$SHALEC_BIN" query -N 2>/dev/null | wc -l)" -lt 1 ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "xdg client never appeared in query -N"
		break
	fi
	sleep 0.1
done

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
sleep 0.2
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
export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale-multi.log"
LAYER_LOG="$XDG_RUNTIME_DIR/layer-multi.log"
CLIENT_LOG="$XDG_RUNTIME_DIR/client-multi.log"

SHALE_HEADLESS_EXTRA_OUTPUTS=1 WLR_BACKENDS=headless WLR_RENDERER_FORCE_SOFTWARE=1 WLR_LIBINPUT_NO_DEVICES=1 \
	"$SHALE_BIN" >"$SHALE_LOG" 2>&1 &
SHALE_PID=$!

i=0
while [ ! -S "$SOCKET" ]; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		fail "multi-output shale never created $SOCKET"
		cat "$SHALE_LOG" >&2
		exit 1
	fi
	sleep 0.1
done

out=$("$SHALEC_BIN" query -M)
mon_count=$(printf '%s\n' "$out" | grep -c .)
[ "$mon_count" -eq 2 ] || fail "layer-shell multi-output expected 2 monitors, got $mon_count: $out"

SHALE_LAYER_OUTPUT_INDEX=1 "$LAYER_SHELL_CLIENT_BIN" >"$LAYER_LOG" 2>&1 &
LAYER_PID2=$!
i=0
while ! grep -q '^mapped$' "$LAYER_LOG"; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		fail "multi-output layer-shell client never mapped"
		cat "$LAYER_LOG" >&2
		cat "$SHALE_LOG" >&2
		exit 1
	fi
	sleep 0.1
done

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

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "layer_shell_smoke: all checks passed"
exit 0
