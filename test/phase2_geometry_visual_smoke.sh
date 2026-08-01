#!/bin/sh
# Phase 2 exit-test evidence (docs/roadmap.md): the visual items -- "Open
# three windows: spiral-BSP tiling with visible gaps, borders, corners, and
# blur all present", "Kill the middle window: tree rebalances, no gap
# left", and "Rotate a subtree: layout updates in one frame, no flicker" --
# are inherently visual/hardware-bound the same way Phase 1's blur evidence
# was. Per docs/execution-plan-2026-07-27.md Step 4, this automates the
# GEOMETRY half of each item through `query -T` (exact and scriptable
# today) and adds one real screencopy pixel capture to prove blur/corners
# actually rendered over the tiled layout. Flicker specifically is a
# single-frame artifact no screenshot catches anyway and is recorded as
# genuinely interactive-only -- see the final section below.
#
# NOTE on "rotate": docs/roadmap.md's tree-op list and this exit item both
# say "rotate", and shale_rotate_tree() exists at the source level
# (src/tree.c), but it is wired to NEITHER an IPC verb (docs/ipc.md's
# `node` table has -F/--flip and -C/--circulate, no rotate) NOR a
# keybind (src/keybind.c). It is exercised only by the tree.c unit test.
# There is currently no way to drive a 90-degree rotate through `shalec` or
# a hardcoded key at all. This script uses `node -F/--flip` (mirror
# children) as the reachable equivalent for "a tree op changes multi-window
# geometry in one IPC call, reflected immediately in query -T" -- which is
# the automatable claim in the exit item -- and records the rotate
# unreachability as a named gap rather than silently treating flip as
# rotate. See docs/phase-audit.md Phase 2 for the recorded decision.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

: "${SHALE_BIN:?}" "${SHALEC_BIN:?}" "${HEADLESS_CLIENT_BIN:?}" "${SCREENCOPY_CLIENT_BIN:?}"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"

SHALE_PID=""
CLIENT_PIDS=""

cleanup() {
	for p in $CLIENT_PIDS; do
		kill "$p" 2>/dev/null
	done
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

geom_check() {
	python3 "$SCRIPT_DIR/tree_geom_check.py" "$@"
}

map_client() {
	n="$1"
	log="$XDG_RUNTIME_DIR/client-$n.log"
	SHALE_HEADLESS_APP_ID="GeomSmoke$n" "$HEADLESS_CLIENT_BIN" >"$log" 2>&1 &
	cpid=$!
	CLIENT_PIDS="$CLIENT_PIDS $cpid"
	wait_for_mapped_client "$log"
}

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

# Visible gaps/borders (roadmap wording) plus blur/corners for the
# screencopy capture below.
"$SHALEC_BIN" config window_gap 8 || fail "config window_gap failed"
"$SHALEC_BIN" config border_width 2 || fail "config border_width failed"
"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled failed"
"$SHALEC_BIN" config blur.strength 6 || fail "config blur.strength failed"
"$SHALEC_BIN" config corner.radius 16 || fail "config corner.radius failed"

mon_json=$("$SHALEC_BIN" query -M --json)
DESK_W=$(printf '%s' "$mon_json" | python3 -c 'import json,sys; print(json.load(sys.stdin)[0]["rectangle"]["width"])')
DESK_H=$(printf '%s' "$mon_json" | python3 -c 'import json,sys; print(json.load(sys.stdin)[0]["rectangle"]["height"])')
[ -n "$DESK_W" ] && [ -n "$DESK_H" ] || fail "could not read monitor rectangle from query -M --json: $mon_json"

# --- Open three windows: spiral-BSP tiling with gaps/borders/corners/blur ---
map_client 1
"$SHALEC_BIN" query -T >"$XDG_RUNTIME_DIR/tree-1.json" || fail "query -T after client 1 failed"
geom_check tiling "$XDG_RUNTIME_DIR/tree-1.json" 1 "$DESK_W" "$DESK_H" 0.90 ||
	fail "one-window tiling geometry check failed (see above)"

map_client 2
"$SHALEC_BIN" query -T >"$XDG_RUNTIME_DIR/tree-2.json" || fail "query -T after client 2 failed"
geom_check tiling "$XDG_RUNTIME_DIR/tree-2.json" 2 "$DESK_W" "$DESK_H" 0.85 ||
	fail "two-window tiling geometry check failed (see above)"

map_client 3
"$SHALEC_BIN" query -T >"$XDG_RUNTIME_DIR/tree-3.json" || fail "query -T after client 3 failed"
geom_check tiling "$XDG_RUNTIME_DIR/tree-3.json" 3 "$DESK_W" "$DESK_H" 0.80 ||
	fail "three-window spiral-BSP tiling geometry check failed (see above)"

# Real pixel capture over the three-window spiral-tiled, blurred, rounded
# layout -- the automatable half of "spiral-BSP tiling with ... blur all
# present" that a geometry check alone can't prove (proves the SceneFX
# render path executed with real variance, same method as Phase 1's
# effects_visual_screencopy_smoke).
sleep 0.3
CAPTURE_LOG="$XDG_RUNTIME_DIR/capture.log"
"$SCREENCOPY_CLIENT_BIN" >"$CAPTURE_LOG" 2>&1
status=$?
cat "$CAPTURE_LOG"
if [ "$status" -ne 0 ] || ! grep -q '^captured ' "$CAPTURE_LOG"; then
	fail "screencopy_client of the three-window spiral tiling failed: $(cat "$CAPTURE_LOG")"
else
	line=$(grep '^captured ' "$CAPTURE_LOG")
	stddev=$(echo "$line" | sed -n 's/.*stddev=\([0-9.]*\).*/\1/p')
	minv=$(echo "$line" | sed -n 's/.*min=\([0-9]*\).*/\1/p')
	maxv=$(echo "$line" | sed -n 's/.*max=\([0-9]*\).*/\1/p')
	awk "BEGIN { exit !($stddev > 0.5) }" ||
		fail "three-window capture looks flat: stddev=$stddev"
	[ "$minv" -lt "$maxv" ] || fail "three-window capture min==max==$minv: blank/solid buffer"
fi

# --- Kill the middle window: tree rebalances, no gap left ---
# "Middle" = the second entry of the tree's flattened leaf listing (lib.sh's
# window_ids_of, a pre-order walk), i.e. the leaf structurally between the
# other two in the current spiral -- not necessarily client #2 by open
# order, since BSP insertion order and tree-walk order aren't guaranteed to
# coincide. Either way this exercises "kill an interior leaf, tree
# rebalances, no gap left", which is what the exit item is actually
# checking.
ids=$(window_ids_of "$(cat "$XDG_RUNTIME_DIR/tree-3.json")")
id_middle=$(printf '%s\n' "$ids" | sed -n '2p')
[ -n "$id_middle" ] || fail "could not identify the middle window's node id"

"$SHALEC_BIN" node -f "$id_middle" || fail "node -f $id_middle (select middle window) failed"
"$SHALEC_BIN" node -k || fail "node -k (kill middle window) failed"

i=0
while true; do
	windowed=$(printf '%s\n' "$(window_ids_of "$("$SHALEC_BIN" query -T)")" | grep -c '^0x')
	[ "$windowed" -eq 2 ] && break
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "tree never rebalanced to 2 windowed leaves after node -k (still $windowed)"
		break
	fi
	sleep 0.1
done

"$SHALEC_BIN" query -T >"$XDG_RUNTIME_DIR/tree-after-kill.json" || fail "query -T after kill failed"
geom_check tiling "$XDG_RUNTIME_DIR/tree-after-kill.json" 2 "$DESK_W" "$DESK_H" 0.85 ||
	fail "post-kill rebalance geometry check failed: tree should retile to fill the desktop with no dead gap"

# --- Flip a subtree: layout updates in one IPC call, no restart needed ---
# (the reachable equivalent of "rotate" -- see file header note). The two
# remaining windows are side-by-side (TYPE_VERTICAL split, per src/tree.c);
# shale_flip_tree() only swaps children when the flip axis matches the
# split type ("vertical" <-> TYPE_VERTICAL), so "vertical" is the argument
# that actually has an effect here, not "horizontal".
"$SHALEC_BIN" node -F vertical || fail "node -F vertical failed"
"$SHALEC_BIN" query -T >"$XDG_RUNTIME_DIR/tree-after-flip.json" || fail "query -T after flip failed"
geom_check rects_changed "$XDG_RUNTIME_DIR/tree-after-kill.json" "$XDG_RUNTIME_DIR/tree-after-flip.json" ||
	fail "node -F horizontal should change window geometry in one call (see above)"
geom_check tiling "$XDG_RUNTIME_DIR/tree-after-flip.json" 2 "$DESK_W" "$DESK_H" 0.85 ||
	fail "post-flip geometry check failed: flip should still fully tile the desktop"

# --- Monocle reorder: changes which window is focused/on-top, tree shape ---
# unchanged. src/tree.c's restack_tiled() raises d->focus to the top in
# monocle mode, so "the reorder action" (docs/roadmap.md) is `node -f`; the
# geometry-shape half (query -T's rectangle set is untouched by a focus
# change alone, since it carries no per-node "focused"/z-order field) is
# automated below. Which window is actually raised on top is a compositing
# fact no query can see -- that remains the interactive-only residue, same
# as the flicker check.
"$SHALEC_BIN" desktop -l monocle || fail "desktop -l monocle failed"
ids_after_flip=$(window_ids_of "$(cat "$XDG_RUNTIME_DIR/tree-after-flip.json")")
id_a=$(printf '%s\n' "$ids_after_flip" | sed -n '1p')
id_b=$(printf '%s\n' "$ids_after_flip" | sed -n '2p')
"$SHALEC_BIN" node -f "$id_a" || fail "node -f $id_a (monocle reorder setup) failed"
"$SHALEC_BIN" query -T >"$XDG_RUNTIME_DIR/tree-monocle-a.json" || fail "query -T (monocle, focus a) failed"
"$SHALEC_BIN" node -f "$id_b" || fail "node -f $id_b (monocle reorder) failed"
"$SHALEC_BIN" query -T >"$XDG_RUNTIME_DIR/tree-monocle-b.json" || fail "query -T (monocle, focus b) failed"
geom_check rects_same "$XDG_RUNTIME_DIR/tree-monocle-a.json" "$XDG_RUNTIME_DIR/tree-monocle-b.json" ||
	fail "monocle reorder (node -f) should NOT change tree shape (see above)"
focused_now=$("$SHALEC_BIN" query -n focused -N)
[ "$focused_now" = "$id_b" ] || fail "expected focused node $id_b after node -f $id_b, got '$focused_now'"
"$SHALEC_BIN" desktop -l tiled || fail "desktop -l tiled (restore) failed"

# --- Genuinely interactive-only residue, recorded rather than faked ---
# "one-frame rotate with no flicker" and "monocle keeps the focused window
# visually on top" are both single-frame/compositing facts: no headless
# query or pixel-variance check distinguishes a flicker-free frame swap
# from a flickering one, and no protocol here reports GPU-composited
# z-order. Both require a real interactive (or nested, DRI3-capable)
# session with a human or a frame-accurate capture tool watching, per
# docs/phase-audit.md Phase 1's identical class of gap for blur screenshots.
echo "NOTE: flicker-on-rotate/flip and monocle on-top z-order are not automatable headlessly; interactive/real-session evidence required (see script header)."

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "phase2_geometry_visual_smoke: all checks passed"
exit 0
