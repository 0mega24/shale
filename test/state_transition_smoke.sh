#!/bin/sh
# Regression coverage for two related bugs found while chasing a blur GPU/
# fan-noise report (docs/perf-plan-2026-07-29.md follow-up):
#
# 1. Blur that's correct right after a window maps/opens but silently stops
#    working the moment anything re-triggers effects apply afterward
#    (typing, focus change, opening another window). Asserted here as
#    "blur_nodes_active from `shalec query --perf` must be identical before
#    and after an ordinary recommit", not just "blur is on once".
#
# 2. Toggling a node from floating back to tiled (`node -t tiled`, which
#    dispatches through NACT_STATE in src/ipc/dispatch.c) left the window at
#    its old floating position/size on screen -- structurally tiled but
#    never relaid out -- until something unrelated (e.g. mapping another
#    window) forced a full relayout. Asserted here as "the node's rectangle
#    must match the tiled single-window layout immediately after the
#    toggle, with no other trigger".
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

"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled failed"
"$SHALEC_BIN" config corner.radius 0 || fail "config corner.radius failed"
"$SHALEC_BIN" config animation.window_open 150 || fail "config animation.window_open failed"
# blur.enabled is only the master switch -- each node also needs its own
# opt-in flag (n->blur, src/surface.c), normally set by a rule() match at
# map time (rules.lua's `rule("*", {blur = true})` in the real config).
# Must be added before the client maps: rule matching happens at window
# creation.
"$SHALEC_BIN" rule -a StateProbe blur=on || fail "rule -a blur=on failed"

blur_active() {
	"$SHALEC_BIN" query --perf | sed -n 's/.*"blur_nodes_active":\([0-9]*\).*/\1/p'
}

rect_of_focused() {
	rect_of "$("$SHALEC_BIN" query -T -n focused)"
}

# SHALE_HEADLESS_RECOMMIT_AFTER_MS=300 recommits an identical buffer ~150ms
# after the window_open animation (150ms) settles -- exactly the "typing"/
# "click" trigger the original blur bug reproduced with.
SHALE_HEADLESS_APP_ID=StateProbe SHALE_HEADLESS_RECOMMIT_AFTER_MS=300 \
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"

sleep 0.1
tiled_active_during_anim=$(blur_active)
[ "$tiled_active_during_anim" = "1" ] ||
	fail "tiled window during open animation: blur_nodes_active=$tiled_active_during_anim, want 1"
tiled_rect=$(rect_of_focused)

i=0
while ! grep -q recommitted "$CLIENT_LOG" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "headless_client never reported recommitted"
		cat "$CLIENT_LOG" >&2
		break
	fi
	sleep 0.1
done
sleep 0.1
tiled_active_after_recommit=$(blur_active)
[ "$tiled_active_after_recommit" = "1" ] ||
	fail "tiled window after settle+recommit: blur_nodes_active=$tiled_active_after_recommit, want 1"

# Float it: blur must stay on, and the rectangle must change to the
# floating box (different from the tiled layout).
"$SHALEC_BIN" node -t floating || fail "node -t floating failed"
sleep 0.2
floating_active=$(blur_active)
[ "$floating_active" = "1" ] ||
	fail "floating window: blur_nodes_active=$floating_active, want 1"
floating_rect=$(rect_of_focused)
[ "$floating_rect" != "$tiled_rect" ] ||
	fail "floating rectangle ($floating_rect) unchanged from tiled rectangle -- node -t floating didn't reposition it"

# And back to tiled, with no other trigger (no new window, no recommit):
# blur must stay on, and -- the actual regression this test exists for --
# the rectangle must snap back to the tiled single-window layout
# immediately, not stay stuck at the old floating position/size.
"$SHALEC_BIN" node -t tiled || fail "node -t tiled failed"
sleep 0.2
retiled_active=$(blur_active)
[ "$retiled_active" = "1" ] ||
	fail "floating->tiled with no other trigger: blur_nodes_active=$retiled_active, want 1"
retiled_rect=$(rect_of_focused)
[ "$retiled_rect" = "$tiled_rect" ] ||
	fail "floating->tiled with no other trigger left rectangle at '$retiled_rect', want back to tiled layout '$tiled_rect'"

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "state_transition_smoke: all checks passed"
exit 0
