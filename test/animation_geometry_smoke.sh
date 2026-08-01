#!/bin/sh
# Stage 1: a floating node's move/resize must land on the correct final
# rectangle immediately (the real layout target is applied synchronously;
# only the on-screen visual is tweened) even with animation.move/resize
# configured, and shale must not hang/crash while a geometry animation runs.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"

SHALE_PID=""
CLIENT_PID=""

cleanup() {
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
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

"$SHALEC_BIN" config animation.move 200 || fail "config animation.move failed"
"$SHALEC_BIN" config animation.resize 200 || fail "config animation.resize failed"

"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!

i=0
while [ "$("$SHALEC_BIN" query -N 2>/dev/null | wc -l)" -lt 1 ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "headless_client never appeared in query -N"
		break
	fi
	sleep 0.1
done

"$SHALEC_BIN" node -t floating || fail "node -t floating failed"

out=$("$SHALEC_BIN" query -T -n focused)
set -- $(rect_of "$out")
x1=$1; y1=$2; w1=$3; h1=$4

"$SHALEC_BIN" node -v 40 15 || fail "node -v 40 15 (move) failed"
out=$("$SHALEC_BIN" query -T -n focused)
set -- $(rect_of "$out")
x2=$1; y2=$2
[ "$x2" -eq "$((x1 + 40))" ] || fail "move: expected x=$((x1 + 40)), got x=$x2 (logical rect must update immediately, not wait for the tween)"
[ "$y2" -eq "$((y1 + 15))" ] || fail "move: expected y=$((y1 + 15)), got y=$y2"

"$SHALEC_BIN" node -z right 20 0 || fail "node -z right 20 0 (resize) failed"
out=$("$SHALEC_BIN" query -T -n focused)
set -- $(rect_of "$out")
w2=$3
[ "$w2" -eq "$((w1 + 20))" ] || fail "resize: expected width=$((w1 + 20)), got width=$w2"

# Give any in-flight geometry tween time to finish, then confirm shale is
# still alive and responsive (no hang/crash from the animation timer path).
sleep 0.3
"$SHALEC_BIN" query -N >/dev/null || fail "shale unresponsive after geometry animation window"

"$SHALEC_BIN" wm -q || fail "wm -q failed"

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "animation_geometry_smoke: all checks passed"
exit 0
