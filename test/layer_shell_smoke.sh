#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
FAILURES=0
. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
LAYER_LOG="$XDG_RUNTIME_DIR/layer.log"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"

SHALE_PID=""
LAYER_PID=""
CLIENT_PID=""

cleanup() {
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$LAYER_PID" ] && kill "$LAYER_PID" 2>/dev/null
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

kill "$LAYER_PID" 2>/dev/null
LAYER_PID=""
sleep 0.2
tree=$("$SHALEC_BIN" query -T -n focused)
case "$tree" in
	*'"rectangle":{"x":0,"y":0,"width":1280,"height":720}'*) ;;
	*) fail "usable area should restore after layer client exits, got '$tree'" ;;
esac

"$SHALEC_BIN" wm -q || fail "wm -q failed"

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "layer_shell_smoke: all checks passed"
exit 0
