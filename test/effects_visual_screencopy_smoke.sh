#!/bin/sh
# Phase 1 exit-test evidence (docs/roadmap.md): "the blur behind a
# transparent client is visible." Real hardware evidence for this is
# blocked here (grim: upstream wl_output teardown bug; Xephyr: host X
# server has no DRI3 -- see docs/phase-audit.md Phase 1). This drives
# wlr-screencopy-v1 directly against the headless GLES2 backend instead:
# a real blurred/transparent window is mapped, a real frame is captured
# through screencopy_client, and the pixel statistics are checked to prove
# real rendering happened (not a blank/flat buffer). This does not
# distinguish "blur" from "no blur" pixel-for-pixel -- it proves the
# SceneFX render path actually executed and produced varied output for a
# scene with blur/corners/opacity configured, which is the automatable
# half of this exit item.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

: "${SHALE_BIN:?}" "${SHALEC_BIN:?}" "${HEADLESS_CLIENT_BIN:?}" "${SCREENCOPY_CLIENT_BIN:?}"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"
CAPTURE_LOG="$XDG_RUNTIME_DIR/capture.log"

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

"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled failed"
"$SHALEC_BIN" config blur.strength 6 || fail "config blur.strength failed"
"$SHALEC_BIN" config corner.radius 16 || fail "config corner.radius failed"
"$SHALEC_BIN" config opacity.default 0.6 || fail "config opacity.default failed"

SHALE_HEADLESS_APP_ID=ScreencopyProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"

# Give the compositor a couple of frame cycles to actually render the
# mapped/blurred/opacity-reduced buffer before capturing.
sleep 0.3

"$SCREENCOPY_CLIENT_BIN" >"$CAPTURE_LOG" 2>&1
status=$?
cat "$CAPTURE_LOG"

if [ "$status" -ne 0 ]; then
	fail "screencopy_client exited $status: $(cat "$CAPTURE_LOG")"
elif ! grep -q '^captured ' "$CAPTURE_LOG"; then
	fail "screencopy_client produced no capture line"
else
	line=$(grep '^captured ' "$CAPTURE_LOG")
	stddev=$(echo "$line" | sed -n 's/.*stddev=\([0-9.]*\).*/\1/p')
	minv=$(echo "$line" | sed -n 's/.*min=\([0-9]*\).*/\1/p')
	maxv=$(echo "$line" | sed -n 's/.*max=\([0-9]*\).*/\1/p')

	# "Not blank/solid": some real pixel variance across the frame, and the
	# min/max range isn't a single flat value.
	awk "BEGIN { exit !($stddev > 0.5) }" ||
		fail "capture looks flat: stddev=$stddev (expected real rendered variance)"
	[ "$minv" -lt "$maxv" ] || fail "capture min==max==$minv: blank/solid buffer"
fi

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "effects_visual_screencopy_smoke: all checks passed"
exit 0
