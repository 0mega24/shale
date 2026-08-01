#!/bin/sh
# Stage 1: a Shale-initiated close (`node -c`) must defer the real
# xdg_toplevel close until a fade animation finishes, and must not leave a
# ghost node behind afterwards.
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

CLOSE_MS=300
"$SHALEC_BIN" config animation.window_close "$CLOSE_MS" ||
	fail "config animation.window_close failed"

SHALE_HEADLESS_APP_ID=CloseAnimProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!

i=0
while [ "$("$SHALEC_BIN" query -N 2>/dev/null | wc -l)" -lt 1 ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "CloseAnimProbe never appeared in query -N"
		break
	fi
	sleep 0.1
done

"$SHALEC_BIN" node -c || fail "node -c failed"

# Immediately after the close request the node must still be present (the
# fade is playing) -- this is the whole point of deferring the real close.
if [ "$("$SHALEC_BIN" query -N 2>/dev/null | wc -l)" -lt 1 ]; then
	fail "node disappeared immediately after node -c; close animation was not deferred"
fi

# After the animation duration (plus margin) the node must be gone -- the
# real close was sent and the client unmapped in response.
gone=0
i=0
while [ "$i" -lt 100 ]; do
	if [ "$("$SHALEC_BIN" query -N 2>/dev/null | wc -l)" -lt 1 ]; then
		gone=1
		break
	fi
	i=$((i + 1))
	sleep 0.05
done
[ "$gone" -eq 1 ] || fail "node still present long after close animation should have finished"

"$SHALEC_BIN" wm -q || fail "wm -q failed"

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "animation_close_smoke: all checks passed"
exit 0
