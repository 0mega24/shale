#!/bin/sh
# Stage 2: animation.profile / rule `animation=` and `animation_curve=`
# wiring. Covers the trickiest precedence case: `animation.profile none`
# must disable every animation kind even when the legacy
# animation.window_close duration is still set to a nonzero value -- the
# profile's (intentionally empty) track set must win, not just its duration.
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

# rule -a / -l round-trip for the new animation options.
"$SHALEC_BIN" rule -a ProfileProbe animation=appear animation_curve=linear ||
	fail "rule -a with animation=/animation_curve= failed"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*'animation=appear'*'animation_curve=linear'*) ;;
	*) fail "rule -l expected animation=appear animation_curve=linear, got '$out'" ;;
esac
"$SHALEC_BIN" rule -r all || fail "rule -r all failed"

# animation.profile none must disable close animation even though
# animation.window_close is still nonzero (legacy fallback must extend
# duration only, never resurrect a track the profile intentionally omits).
"$SHALEC_BIN" config animation.profile none || fail "config animation.profile none failed"
"$SHALEC_BIN" config animation.window_close 300 || fail "config animation.window_close failed"

SHALE_HEADLESS_APP_ID=ProfileNoneProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!

i=0
while [ "$("$SHALEC_BIN" query -N 2>/dev/null | wc -l)" -lt 1 ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "ProfileNoneProbe never appeared in query -N"
		break
	fi
	sleep 0.1
done

"$SHALEC_BIN" node -c || fail "node -c failed"

# With profile=none the close must be instant: the node should already be
# gone almost immediately, well before the 300ms legacy duration would
# suggest if it were (wrongly) still driving a deferred close.
sleep 0.1
if [ "$("$SHALEC_BIN" query -N 2>/dev/null | wc -l)" -ge 1 ]; then
	fail "node still present 100ms after node -c with animation.profile=none; close should have been instant"
fi

"$SHALEC_BIN" wm -q || fail "wm -q failed"

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "animation_profile_smoke: all checks passed"
exit 0
