#!/bin/sh
# Regression coverage for the border/content geometry mismatch also found on
# an ordinary (non-transient) floating window: toggling a plain toplevel to
# floating (`node -t floating`) gives it a ratio-based default box, then the
# client keeps its own committed content size -- no problem, that permanent
# gap is by design (see contract/rule.sh's FloatProbe case). The bug is a
# floating client later recommitting a *different* size on its own, without
# shale ever requesting a resize, observed with Nemo's main window across a
# TTY VT switch: nothing resynced the border to the new content size, so it
# stayed drawn for the stale box while the content buffer was smaller/larger,
# letting the background peek through on whichever edges differed.
# resync_floating_box_to_surface_size() (src/surface.c) now covers this for
# ordinary floating windows too, not just transient ones.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

: "${SHALE_BIN:?}" "${SHALEC_BIN:?}" "${HEADLESS_CLIENT_BIN:?}"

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

"$SHALEC_BIN" config border_width 2 || fail "config border_width failed"

SHALE_HEADLESS_APP_ID=FloatResync SHALE_HEADLESS_RESIZE_AFTER_MS=200 \
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"

"$SHALEC_BIN" node -t floating || fail "node -t floating failed"

rect_before=$(rect_of "$("$SHALEC_BIN" query -T -n focused)")
# node -t floating's default box is ratio-based (0.5w x 0.6h of the desktop),
# not sized to content -- the client's 100x100 buffer deliberately doesn't
# fill it, same permanent gap contract/rule.sh's FloatProbe case exercises.
# That's not what this test is about; just confirm it's not already at the
# post-resize size before the client resizes itself.
case "$rect_before" in
	*" 64 49") fail "floating box already at post-resize size before client resized: got '$rect_before'" ;;
	*) ;;
esac

i=0
while ! grep -q resized "$CLIENT_LOG" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "headless_client never reported resized"
		cat "$CLIENT_LOG" >&2
		break
	fi
	sleep 0.1
done
sleep 0.2

rect_after=$(rect_of "$("$SHALEC_BIN" query -T -n focused)")
# 60x45 content + 2*border_width(2) = 64x49 -- the regression check: without
# resync_floating_box_to_surface_size() covering non-transient floating
# windows, the box stays at 104x104 forever even though the client committed
# a different size on its own.
case "$rect_after" in
	*" 64 49") ;;
	*) fail "floating box after client-initiated resize (no shale-requested resize): got '$rect_after', want width/height 64 49 -- border/content geometry did not resync" ;;
esac

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "floating_resync_smoke: all checks passed"
exit 0
