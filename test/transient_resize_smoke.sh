#!/bin/sh
# Regression coverage for the border/content geometry mismatch found on a
# real Nemo delete-confirmation dialog: a transient window (xdg_toplevel
# with a parent, auto-floated per src/surface.c's toplevel_is_transient())
# commits a placeholder size at map, then a *different* real size once its
# content finishes laying out -- without shale ever requesting a resize.
# Nothing re-synced the outer box/border to that new size, so the border
# stayed drawn for the stale map-time box while the content buffer was a
# different size, letting the background peek through on whichever edges
# differed. resync_floating_box_to_surface_size() (src/surface.c) fixes
# this for transient windows specifically.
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

SHALE_HEADLESS_APP_ID=TransientParent SHALE_HEADLESS_CHILD=1 \
	SHALE_HEADLESS_CHILD_RESIZE_AFTER_MS=200 \
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"

i=0
while ! grep -q child-mapped "$CLIENT_LOG" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "headless_client never reported child-mapped"
		cat "$CLIENT_LOG" >&2
		break
	fi
	sleep 0.1
done

# query -N used to omit floating nodes entirely (fixed alongside this);
# use it to find the transient child's id, the same way a real diagnostic
# session would.
child_id=""
i=0
while [ -z "$child_id" ]; do
	ids=$("$SHALEC_BIN" query -N 2>/dev/null)
	for id in $ids; do
		state=$("$SHALEC_BIN" query -T -n "$id" 2>/dev/null)
		case "$state" in
			*'"state":"floating"'*'"title":"shale-contract-test-child"'*) child_id="$id" ;;
		esac
	done
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "never found the transient child's floating node via query -N"
		cat "$CLIENT_LOG" >&2
		break
	fi
	[ -n "$child_id" ] || sleep 0.1
done
[ -n "$child_id" ] || exit 1

rect_before=$(rect_of "$("$SHALEC_BIN" query -T -n "$child_id")")
# 80x60 content + 2*border_width(2) = 84x64
case "$rect_before" in
	*" 84 64") ;;
	*) fail "child box before resize: got '$rect_before', want width/height 84 64" ;;
esac

i=0
while ! grep -q child-resized "$CLIENT_LOG" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "headless_client never reported child-resized"
		cat "$CLIENT_LOG" >&2
		break
	fi
	sleep 0.1
done
sleep 0.2

rect_after=$(rect_of "$("$SHALEC_BIN" query -T -n "$child_id")")
# 120x90 content + 2*border_width(2) = 124x94 -- this is the actual
# regression check: without resync_floating_box_to_surface_size(), the box
# stays at 84x64 forever even though the client committed a different size.
case "$rect_after" in
	*" 124 94") ;;
	*) fail "child box after client-initiated resize (no shale-requested resize): got '$rect_after', want width/height 124 94 -- border/content geometry did not resync" ;;
esac

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "transient_resize_smoke: all checks passed"
exit 0
