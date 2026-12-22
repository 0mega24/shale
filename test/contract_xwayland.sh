#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

shale_env
X11_LOG="$XDG_RUNTIME_DIR/x11.log"
WL_PID=""

cleanup() {
	[ -n "$WL_PID" ] && kill "$WL_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

startup="$X11_CLIENT_BIN >'$X11_LOG' 2>&1"
if [ "${SHALE_XWAYLAND_USE_STARTUP:-0}" = 1 ]; then
	shale_start "$SHALE_BIN" -s "$startup"
else
	# Exercise plain startup, with X11 launch from Lua autostart instead of -s.
	mkdir -p "$XDG_CONFIG_HOME/shale"
	echo 'autostart(os.getenv("SHALE_X11_PROBE_COMMAND"))' >"$XDG_CONFIG_HOME/shale/init.lua"
	shale_start SHALE_X11_PROBE_COMMAND="$startup" "$SHALE_BIN"
fi

# Xwayland startup is slow on a loaded runner (docs/known-issues.md). Shale starts the client,
# so wait_for_mapped_client (which needs it as $!) does not apply; the log here is fresh.
wait_until "X11 client never reported mapped" 10 grep -q mapped "$X11_LOG" ||
	cat "$X11_LOG" "$SHALE_LOG" >&2

# XCB's mapped log precedes compositor association/map processing.
xprobe_in_tree() {
	"$SHALEC_BIN" query -T | grep -q '"app_id":"XProbe".*"title":"xwayland-contract"'
}
wait_until "query -T expected managed Xwayland XProbe client" 5 xprobe_in_tree ||
	cat "$SHALE_LOG" >&2

out=$(WAYLAND_DISPLAY=wayland-0 timeout 20 "$EXT_IMAGE_COPY_CLIENT_BIN" XProbe --any-size 2>&1)
status=$?
[ "$status" -eq 0 ] || fail "X11 isolated image capture failed $status: $out"
case "$out" in
 *"captured-window "*) ;;
 *) fail "X11 capture did not produce a window frame: $out" ;;
esac

"$SHALEC_BIN" rule -a XProbe state=floating || fail "rule -a XProbe state=floating failed"
"$SHALEC_BIN" node -k || fail "node -k on Xwayland client failed"

no_nodes() {
	[ -z "$("$SHALEC_BIN" query -N 2>/dev/null)" ]
}
wait_until "Xwayland node remained after node -k" 5 no_nodes || "$SHALEC_BIN" query -T >&2

# The step list: X11 scenarios with no client of their own. The test creates the wait-file
# files to let the client go on.
display=$(sed -n 's/.*xwayland: DISPLAY=\(:[0-9]*\).*/\1/p' "$SHALE_LOG" | head -n1)
[ -n "$display" ] || fail "x11 steps: no xwayland DISPLAY in $SHALE_LOG"
XSTEP_LOG="$XDG_RUNTIME_DIR/xstep.log"
go1="$XDG_RUNTIME_DIR/xstep-go1"
go2="$XDG_RUNTIME_DIR/xstep-go2"

xstep_start() {
	rm -f "$go1" "$go2"
	DISPLAY="$display" timeout 30 "$X11_CLIENT_BIN" "$@" >"$XSTEP_LOG" 2>&1 &
	steps_pid=$!
}

# Waits until the XStep window is (yes) or is not (no) a node in query -T.
wait_xstep() {
	if [ "$1" = yes ]; then
		_wx_check=tree_has
	else
		_wx_check=tree_lacks
	fi
	wait_until "x11 steps: $2" 5 "$_wx_check" '"app_id":"XStep"' || { cat "$XSTEP_LOG" >&2; return 1; }
}

wait_step() {
	wait_until "x11 steps: step $1 never ran" 5 grep -qx "step $1" "$XSTEP_LOG" || { cat "$XSTEP_LOG" >&2; return 1; }
}

xstep_start map wait-file "$go1" destroy
wait_xstep yes "XStep never mapped"
# shale-lv0: a tiled window gets the exact size of its tile, inside the border.
xstep_fills() {
	"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
w = next(w for w in json.load(sys.stdin) if w["app_id"] == "XStep")
r, c, b = w["rectangle"], w["content_size"], 2 * int(sys.argv[1])
sys.exit((r["width"] - b, r["height"] - b) != (c["width"], c["height"]))' "$("$SHALEC_BIN" config border_width)"
}
wait_until "x11 steps: tiled XStep does not fill its tile" 5 xstep_fills ||
	"$SHALEC_BIN" query --windows >&2
touch "$go1"
wait "$steps_pid" || fail "x11 steps exited with an error: $(cat "$XSTEP_LOG")"
wait_xstep no "XStep stayed after destroy"

# shale-bf9.33: a mapped window becomes override-redirect, and the reverse. It leaves its old
# role (tree or unmanaged) and enters the new one.
xstep_start map wait-file "$go1" override-redirect on move 300 300 wait-file "$go2" unmap destroy
wait_xstep yes "managed XStep never mapped"
touch "$go1"
wait_step move
wait_xstep no "XStep stayed in the tree after it became override-redirect"
touch "$go2"
wait "$steps_pid" || fail "x11 steps (to override-redirect) failed: $(cat "$XSTEP_LOG")"

xstep_start override-redirect on map wait-file "$go1" override-redirect off move 300 300 \
	wait-file "$go2" destroy
wait_step map
touch "$go1"
wait_step move
wait_xstep yes "XStep never entered the tree after it stopped being override-redirect"
touch "$go2"
wait "$steps_pid" || fail "x11 steps (to managed) failed: $(cat "$XSTEP_LOG")"
wait_xstep no "XStep stayed after destroy"
"$SHALEC_BIN" query -T >/dev/null || fail "shale stopped answering after the override-redirect steps"

# shale-bf9.36: a floating window cannot move itself off every monitor; partly off is its choice.
"$SHALEC_BIN" rule -a XStep state=floating || fail "rule -a XStep state=floating failed"
xstep_box() {
	"$SHALEC_BIN" query --windows | grep -q "\"app_id\":\"XStep\".*\"rectangle\":{$1,"
}
xstep_start map wait-file "$go1" move -5000 -5000 wait-file "$go2" move -50 100 sleep 2000 destroy
wait_until "x11 steps: floating XStep never mapped" 5 xstep_box '"x":[0-9]*,"y":[0-9]*' ||
	cat "$XSTEP_LOG" >&2
touch "$go1"
wait_until "x11 steps: XStep moved off every monitor" 5 xstep_box '"x":0,"y":0' ||
	"$SHALEC_BIN" query --windows >&2
touch "$go2"
wait_until "x11 steps: XStep partly off a monitor was moved" 5 xstep_box '"x":-5[0-9],"y":[0-9]*' ||
	"$SHALEC_BIN" query --windows >&2
wait "$steps_pid" || fail "x11 steps (floating move) failed: $(cat "$XSTEP_LOG")"
"$SHALEC_BIN" rule -r all || fail "rule -r all after the floating move steps failed"

for bad in "nosuchstep" "override-redirect maybe" "move 1 x"; do
	# shellcheck disable=SC2086 # each case is a word list
	if DISPLAY="$display" timeout 10 "$X11_CLIENT_BIN" $bad >/dev/null 2>&1; then
		fail "x11 steps: '$bad' should fail"
	fi
done

# shale-bf9.19: Xwayland exits 10 s after its last client and starts again for the next one. That
# is a new X server: it needs the seat again (clipboard) and has new atom ids. The extra atom
# makes sure that _NET_FRAME_EXTENTS does not get its old id back by luck.
wait_until "restart: idle Xwayland never exited" 20 grep -q "Restarting Xwayland (lazy)" "$SHALE_LOG" ||
	cat "$SHALE_LOG" >&2
WL_LOG="$XDG_RUNTIME_DIR/wl.log"
mkfifo "$XDG_RUNTIME_DIR/wl.cmd"
exec 3<>"$XDG_RUNTIME_DIR/wl.cmd"
WAYLAND_DISPLAY=wayland-0 "$DESKTOP_PROTOCOL_CLIENT_BIN" <&3 >"$WL_LOG" 2>&1 &
WL_PID=$!
wait_until "restart: Wayland client never ready" 5 grep -qx ready "$WL_LOG" || cat "$WL_LOG" >&2
wl_command() {
	echo "$1" >&3
	wait_until "restart: Wayland client: $1" 10 grep -qx "done $1" "$WL_LOG" || cat "$WL_LOG" >&2
}
payload=shale-wire-selection-payload # what desktop_protocol_client copies and expects
xstep_start atom SHALE_SHIFT_ATOM_IDS map extents 2 wait-file "$go1" copy "$payload" \
	wait-file "$go2" paste "$payload" destroy
wait_step extents
# wlroots gives the clipboard only to a focused X11 window.
wait_until "restart: XStep has no focus" 5 keyboard_on XStep
touch "$go1"
wl_command clipboard-read
wl_command clipboard
touch "$go2"
wait "$steps_pid" || fail "restart: x11 steps failed: $(cat "$XSTEP_LOG")"

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish contract_xwayland
