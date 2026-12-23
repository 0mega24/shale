#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

shale_env
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"
CLIENT_LOG2="$XDG_RUNTIME_DIR/client2.log"

CLIENT_PID=""
CLIENT_PID2=""

cleanup() {
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$CLIENT_PID2" ] && kill "$CLIENT_PID2" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

shale_start SHALE_HEADLESS_EXTRA_OUTPUTS=1 "$SHALE_BIN"

out=$("$SHALEC_BIN" query -M)
mon_count=$(printf '%s\n' "$out" | grep -c .)
[ "$mon_count" -eq 2 ] || fail "expected 2 headless monitors, got $mon_count: $out"

# docs/ipc.md §4 identity selector "<MAKE>:<MODEL>:<SERIAL>". Headless outputs have no
# EDID, so they fall back to "unknown:unknown:<connector>", which is still distinct per
# output. Only the selector for a connected monitor is tested here.
mon_json=$("$SHALEC_BIN" query -M --json)
identities=$(printf '%s' "$mon_json" | python3 -c '
import json, sys
for m in json.load(sys.stdin):
	ident = m["identity"]
	print("%s:%s:%s|%s" % (ident["make"], ident["model"], ident["serial"], m["connector"]))
')
first_identity=$(printf '%s\n' "$identities" | sed -n '1p' | cut -d'|' -f1)
first_connector=$(printf '%s\n' "$identities" | sed -n '1p' | cut -d'|' -f2)
second_identity=$(printf '%s\n' "$identities" | sed -n '2p' | cut -d'|' -f1)
second_connector=$(printf '%s\n' "$identities" | sed -n '2p' | cut -d'|' -f2)
[ -n "$first_identity" ] && [ -n "$second_identity" ] ||
	fail "could not extract two monitor identities from query -M --json: $mon_json"
[ "$first_identity" != "$second_identity" ] ||
	fail "expected distinct identities for two headless monitors, got '$first_identity' twice"

out=$("$SHALEC_BIN" query -m "$first_identity" -M --json)
case "$out" in
	*"\"connector\":\"$first_connector\""*) ;;
	*) fail "query -m <identity selector> -M --json should resolve the matching monitor ($first_identity -> $first_connector), got '$out'" ;;
esac
out=$("$SHALEC_BIN" query -m "$second_identity" -M --json)
case "$out" in
	*"\"connector\":\"$second_connector\""*) ;;
	*) fail "query -m <identity selector> -M --json should resolve the matching monitor ($second_identity -> $second_connector), got '$out'" ;;
esac

EXPECT_FAIL_CONTAINS="no such monitor"
expect_fail "query -m <bogus identity selector> -N" "$SHALEC_BIN" query -m "nope:nope:nope" -N

"$SHALEC_BIN" desktop -n left || fail "desktop -n left on first monitor failed"
"$SHALEC_BIN" monitor -f next || fail "monitor -f next for desktop move setup failed"
"$SHALEC_BIN" desktop -n right || fail "desktop -n right on second monitor failed"
EXPECT_FAIL_CONTAINS="cannot move the only desktop"
expect_fail "desktop -m prev should not empty a monitor" "$SHALEC_BIN" desktop -m prev
"$SHALEC_BIN" monitor -f prev || fail "monitor -f prev for desktop move setup failed"
"$SHALEC_BIN" monitor -a move || fail "monitor -a move failed"
"$SHALEC_BIN" desktop -f move || fail "desktop -f move failed"
"$SHALEC_BIN" desktop -m next || fail "desktop -m next failed"
out=$("$SHALEC_BIN" query -T)
[ "$out" = '{"version":2,"type":"tree","root":null}' ] || fail "query -T on source monitor after moving focused empty desktop expected empty-tree wrapper, got '$out'"
"$SHALEC_BIN" monitor -f next || fail "monitor -f next after desktop -m failed"
"$SHALEC_BIN" desktop -f move || fail "desktop -f moved desktop on destination monitor failed"
out=$("$SHALEC_BIN" query -T)
[ "$out" = '{"version":2,"type":"tree","root":null}' ] || fail "query -T on moved empty desktop expected empty-tree wrapper, got '$out'"
"$SHALEC_BIN" desktop -m prev || fail "desktop -m prev (move back) failed"
"$SHALEC_BIN" monitor -f prev || fail "monitor -f prev after desktop move-back failed"
"$SHALEC_BIN" desktop -f left || fail "desktop -f left before node tests failed"
# A swap exchanges the windows. The desktops stay on their monitors.
"$SHALEC_BIN" desktop -s right || fail "desktop -s right failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "left
move
right" ] || fail "query -D after cross-monitor desktop swap expected left/move/right, got '$out'"
"$SHALEC_BIN" desktop left -s right || fail "desktop -s restore failed"
"$SHALEC_BIN" desktop -f left || fail "desktop -f left after the swaps failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "left
move
right" ] || fail "query -D after cross-monitor desktop swap restore expected left/move/right, got '$out'"
"$SHALEC_BIN" monitor -s next || fail "monitor -s next failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "right
left
move" ] || fail "query -D after monitor -s next expected right/left/move, got '$out'"
"$SHALEC_BIN" monitor -s next || fail "monitor -s next restore failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "left
move
right" ] || fail "query -D after monitor -s next restore expected left/move/right, got '$out'"
out=$("$SHALEC_BIN" query -m focused -D)
[ "$out" = "left
move" ] || fail "query -m focused -D expected left/move, got '$out'"
out=$("$SHALEC_BIN" query -m next -D)
[ "$out" = "right" ] || fail "query -m next -D expected right, got '$out'"
"$SHALEC_BIN" overview open --mode workspaces ||
	fail "workspace carousel should span both headless monitors"
"$SHALEC_BIN" overview close || fail "multi-monitor workspace carousel close failed"
# The overview close animation (~200 ms) has no observable state, so wait out its time.
sleep 0.3
out=$("$SHALEC_BIN" query -d right -D)
[ "$out" = "right" ] || fail "query -d right -D expected right, got '$out'"
out=$("$SHALEC_BIN" query -m focused -M)
left_mon="$out"
left_mon_count=$(printf '%s\n' "$left_mon" | grep -c .)
[ "$left_mon_count" -eq 1 ] || fail "query -m focused -M expected one monitor, got '$left_mon'"
out=$("$SHALEC_BIN" query -d right -M)
right_mon="$out"
right_mon_count=$(printf '%s\n' "$right_mon" | grep -c .)
[ "$right_mon_count" -eq 1 ] || fail "query -d right -M expected one monitor, got '$right_mon'"
[ "$left_mon" != "$right_mon" ] || fail "query -d right -M should resolve the other monitor, got '$right_mon'"

SHALE_HEADLESS_APP_ID=MonFollow "$SHALEC_BIN" rule -a MonFollow monitor=next follow=on \
	|| fail "rule -a MonFollow monitor=next follow=on failed"
SHALE_HEADLESS_APP_ID=MonFollow "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"
wait_until "MonFollow never reached the tree" 5 tree_has '"app_id":"MonFollow"'
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"app_id":"MonFollow"'*) ;;
	*) fail "monitor=next follow=on should focus next monitor with MonFollow, got '$out'" ;;
esac
kill "$CLIENT_PID" 2>/dev/null
wait "$CLIENT_PID" 2>/dev/null || true
CLIENT_PID=""
wait_until "MonFollow should unmap before monitor follow cleanup continues" 5 tree_lacks '"app_id":"MonFollow"'
"$SHALEC_BIN" rule -r all || fail "rule -r all after monitor follow rule failed"
"$SHALEC_BIN" monitor -f prev || fail "monitor -f prev after monitor follow cleanup failed"

SHALE_HEADLESS_APP_ID=MonProbe "$SHALEC_BIN" rule -a MonProbe monitor=next \
	|| fail "rule -a MonProbe monitor=next failed"
SHALE_HEADLESS_APP_ID=MonProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"
# Focus remains on the source monitor while MonProbe is routed to the other
# monitor. A successful open therefore proves collection is global rather than
# accidentally following only the focused monitor.
"$SHALEC_BIN" overview open --mode expose ||
	fail "global expose should collect a window from the non-focused monitor"
"$SHALEC_BIN" overview close || fail "global expose close failed"
sleep 0.3
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"app_id":"MonProbe"'*) fail "monitor=next rule should keep MonProbe off source monitor, got '$out'" ;;
	*) ;;
esac
"$SHALEC_BIN" monitor -f next || fail "monitor -f next after monitor rule failed"
wait_until "MonProbe never reached the next monitor" 5 tree_has '"app_id":"MonProbe"'
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"app_id":"MonProbe"'*) ;;
	*) fail "monitor=next rule should place MonProbe on next monitor, got '$out'" ;;
esac
kill "$CLIENT_PID" 2>/dev/null
wait "$CLIENT_PID" 2>/dev/null || true
CLIENT_PID=""
wait_until "MonProbe should unmap before monitor rule cleanup continues" 5 tree_lacks '"app_id":"MonProbe"'
"$SHALEC_BIN" rule -r all || fail "rule -r all after monitor rule failed"
"$SHALEC_BIN" monitor -f prev || fail "monitor -f prev after monitor rule cleanup failed"

SHALE_HEADLESS_APP_ID=PreselKeep "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"
wait_until "PreselKeep never reached the tree" 5 tree_has PreselKeep
"$SHALEC_BIN" node -p east || fail "node -p east before desktop rule route failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"client":null'*) ;;
	*) fail "left desktop should have a presel placeholder before routed map, got '$out'" ;;
esac

"$SHALEC_BIN" rule -a PreselRoute desktop=right || fail "rule -a PreselRoute desktop=right failed"
SHALE_HEADLESS_APP_ID=PreselRoute "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
CLIENT_PID2=$!
wait_for_mapped_client "$CLIENT_LOG2"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"app_id":"PreselRoute"'*) fail "desktop=right rule should keep PreselRoute off source monitor, got '$out'" ;;
	*) ;;
esac
case "$out" in
	*'"client":null'*) ;;
	*) fail "source presel placeholder should survive desktop=right routed map, got '$out'" ;;
esac
"$SHALEC_BIN" monitor -f next || fail "monitor -f next after presel route failed"
wait_until "PreselRoute never reached the right desktop" 5 tree_has '"app_id":"PreselRoute"'
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"app_id":"PreselRoute"'*) ;;
	*) fail "desktop=right rule should place PreselRoute on right desktop, got '$out'" ;;
esac
kill "$CLIENT_PID" 2>/dev/null
kill "$CLIENT_PID2" 2>/dev/null
wait "$CLIENT_PID" 2>/dev/null || true
wait "$CLIENT_PID2" 2>/dev/null || true
CLIENT_PID=""
CLIENT_PID2=""
"$SHALEC_BIN" rule -r all || fail "rule -r all after presel route rule failed"
"$SHALEC_BIN" monitor -f prev || fail "monitor -f prev after presel route cleanup failed"

"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!

wait_for_mapped_client "$CLIENT_LOG"
wait_until "mapped client never reached the tree" 5 windowed_count_is 1

out=$("$SHALEC_BIN" query -T)
nid=$(window_ids_of "$out" | sed -n '1p')
case "$nid" in
	0x*) ;;
	*) fail "could not extract mapped node id before node -m, got '$out'" ;;
esac
nidfield="\"id\":\"$nid\""

"$SHALEC_BIN" node -m next || fail "node -m next failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*"$nidfield"*) fail "query -T on source monitor after node -m next should not contain $nid, got '$out'" ;;
	*) ;;
esac

# shale-7z4: it stays on its own monitor, not on the focused one.
"$SHALEC_BIN" node "$nid" -t floating || fail "node $nid -t floating failed"
"$SHALEC_BIN" node "$nid" -t tiled || fail "node $nid -t tiled failed"
tree_lacks "$nidfield" || fail "node $nid -t tiled moved the window to the focused monitor"

"$SHALEC_BIN" node -f "$nid" || fail "node -f moved node $nid failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*"$nidfield"*) ;;
	*) fail "query -T after focusing moved node expected focused monitor to contain $nid, got '$out'" ;;
esac

"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
CLIENT_PID2=$!

wait_for_mapped_client "$CLIENT_LOG2"
wait_until "new window after focusing moved node expected 2 windows on destination monitor" 5 windowed_count_is 2

out=$("$SHALEC_BIN" query -T)
window_count=$(window_ids_of "$out" | grep -c '^0x')
[ "$window_count" -eq 2 ] || fail "new window after focusing moved node expected 2 windows on destination monitor, got $window_count: $out"
case "$out" in
	*"$nidfield"*) ;;
	*) fail "destination monitor lost moved node $nid after mapping second client, got '$out'" ;;
esac

"$SHALEC_BIN" monitor -f prev || fail "monitor -f prev after destination insert failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*"$nidfield"*) fail "source monitor should not contain moved node $nid after destination insert, got '$out'" ;;
	*) ;;
esac

# shale-l8mv: a change shows at once on a monitor without the focus.
sizes() { # of the two windows there
	"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print(*sorted("%dx%d" % (w["rectangle"]["width"], w["rectangle"]["height"]) for w in json.load(sys.stdin)))
'
}
start=$(sizes)
"$SHALEC_BIN" config window_gap 40 || fail "config window_gap 40 failed"
[ "$(sizes)" != "$start" ] || fail "config window_gap did not change the layout of the other monitor: $start"
"$SHALEC_BIN" wm --restart || fail "wm --restart failed"
[ "$(sizes)" = "$start" ] || fail "wm --restart did not change the layout of the other monitor: $(sizes), not $start"
"$SHALEC_BIN" node "$nid" -r 0.3 || fail "node $nid -r on the other monitor failed"
[ "$(sizes)" != "$start" ] || fail "node -r did not change the layout of the other monitor: $start"

"$SHALEC_BIN" monitor -f next || fail "monitor -f next before moving original node back failed"
"$SHALEC_BIN" node -f "$nid" || fail "node -f $nid before moving back failed"
"$SHALEC_BIN" node -m prev || fail "node -m prev failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*"$nidfield"*) fail "query -T on second monitor after node -m prev should not contain $nid, got '$out'" ;;
	*) ;;
esac

"$SHALEC_BIN" monitor -f prev || fail "monitor -f prev after moving node back failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*"$nidfield"*) ;;
	*) fail "query -T on original monitor expected $nid after node -m prev, got '$out'" ;;
esac

# shale-jf1n: monitor -d shows what it showed. When that desktop goes, it shows the one before.
nid_shows() { # FOCUSED
	"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
w = next(w for w in json.load(sys.stdin) if w["id"] == sys.argv[1])
sys.exit(not (w["visible"] and str(w["focused"]) == sys.argv[2]))
' "$nid" "$1"
}
"$SHALEC_BIN" node "$nid" -d move || fail "node -d move before monitor -d failed"
"$SHALEC_BIN" desktop -f move || fail "desktop -f move before monitor -d failed"
"$SHALEC_BIN" monitor -d left move || fail "monitor -d left move failed"
[ "$("$SHALEC_BIN" query -D -d focused)" = move ] && nid_shows True ||
	fail "monitor -d changed the desktop that the monitor shows"
for focused in True False; do
	[ "$focused" = True ] && state=tiled || state=floating
	"$SHALEC_BIN" node "$nid" -t "$state" || fail "node -t $state before the shown desktop goes failed"
	"$SHALEC_BIN" desktop -f move || fail "desktop -f move before the shown desktop goes failed"
	"$SHALEC_BIN" monitor -a gone || fail "monitor -a gone failed"
	"$SHALEC_BIN" desktop -f gone || fail "desktop -f gone failed"
	[ "$focused" = True ] || "$SHALEC_BIN" monitor -f next || fail "monitor -f next failed"
	"$SHALEC_BIN" monitor "$first_identity" -d left move || fail "monitor -d without the shown desktop failed"
	nid_shows "$focused" || fail "monitor -d without the shown desktop: move is not shown ($state, focused: $focused)"
done
"$SHALEC_BIN" node "$nid" -t tiled || fail "node -t tiled after monitor -d failed"
"$SHALEC_BIN" node "$nid" -d left || fail "node -d left after monitor -d failed"
"$SHALEC_BIN" desktop -f left || fail "desktop -f left after monitor -d failed"

"$SHALEC_BIN" monitor "$second_identity" --pos 222,111 \
	|| fail "targeted monitor position failed"
out=$("$SHALEC_BIN" query -m "$second_identity" -M --json)
case "$out" in
	*'"rectangle":{"x":222,"y":111'*) ;;
	*) fail "targeted output configuration hit the wrong monitor: '$out'" ;;
esac

# wlroots re-places the auto-positioned first output; its monitor rect must follow (shale-60v).
"$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
a, b = (m["rectangle"] for m in json.load(sys.stdin))
apart = (a["x"] + a["width"] <= b["x"] or b["x"] + b["width"] <= a["x"] or
         a["y"] + a["height"] <= b["y"] or b["y"] + b["height"] <= a["y"])
sys.exit(0 if apart else "monitor rects overlap: %s %s" % (a, b))
' || fail "auto-positioned monitor kept a stale rect after a fixed position"

"$SHALEC_BIN" monitor "$second_identity" --enabled false \
	|| fail "disabling non-final output by identity failed"
out=$("$SHALEC_BIN" query -M)
[ "$(printf '%s\n' "$out" | grep -c .)" -eq 1 ] \
	|| fail "expected one live monitor after disable, got '$out'"
"$SHALEC_BIN" monitor "$second_identity" --enabled true --transform 180 \
	|| fail "re-enabling disabled output by identity failed"
out=$("$SHALEC_BIN" query -m "$second_identity" -M --json)
case "$out" in
	*'"transform":"180"'*'"enabled":true'*) ;;
	*) fail "re-enabled output did not report configured state: '$out'" ;;
esac

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

# The dock part needs the shim: a bundled build stops here.
[ -z "${BUNDLED:-}" ] || finish contract_multimonitor

# shale-y9w.3.1: a dock gives its monitors other connectors after a replug. Two monitors of one model
# leave and swap connectors; each takes back its desktop, window and focus. S1 has a role (park).
FAKE_EDID="$XDG_RUNTIME_DIR/edid"
plugged_are() { # each SERIAL@CONNECTOR with an output; a parked monitor has none
	"$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
got = sorted(m["identity"]["serial"] + "@" + m["connector"] for m in json.load(sys.stdin) if m["enabled"])
assert got == sorted(sys.argv[1:]), got
' "$@"
}
plug_as() { # CONNECTOR SERIAL
	echo "$1 DEL U2720Q $2" >"$FAKE_EDID"
	kill -USR2 "$SHALE_PID"
}
echo "eDP-1 AUO PANEL L1" >"$FAKE_EDID"
shale_start LD_PRELOAD="$FAKE_EDID_SO" FAKE_EDID="$FAKE_EDID" "$SHALE_BIN"
"$SHALEC_BIN" group -r desk DEL:U2720Q:S1 || fail "group -r desk failed"
plug_as DP-3 S1
wait_until "S1 is not on DP-3" 5 plugged_are L1@eDP-1 S1@DP-3
plug_as DP-4 S2
wait_until "S2 is not on DP-4" 5 plugged_are L1@eDP-1 S1@DP-3 S2@DP-4
open_docked() { # SERIAL LOG
	"$SHALEC_BIN" monitor -f "DEL:U2720Q:$1" || fail "monitor -f $1 failed"
	"$SHALEC_BIN" monitor -a "work-$1" || fail "monitor -a work-$1 failed"
	"$SHALEC_BIN" desktop -f "work-$1" || fail "desktop -f work-$1 failed"
	SHALE_HEADLESS_APP_ID="Dock$1" "$HEADLESS_CLIENT_BIN" >"$2" 2>&1 &
	wait_for_mapped_client "$2"
}
open_docked S1 "$CLIENT_LOG"
CLIENT_PID=$!
open_docked S2 "$CLIENT_LOG2"
CLIENT_PID2=$!
kill -HUP "$SHALE_PID"
wait_until "S2 did not leave" 5 plugged_are L1@eDP-1 S1@DP-3
kill -HUP "$SHALE_PID"
wait_until "S1 did not leave" 5 plugged_are L1@eDP-1
wait_until "focus after the undock" 3 focus_valid
plug_as DP-4 S1
wait_until "S1 is not on DP-4" 5 plugged_are L1@eDP-1 S1@DP-4
plug_as DP-3 S2
wait_until "S2 is not on DP-3" 5 plugged_are L1@eDP-1 S1@DP-4 S2@DP-3
wait_until "focus after the replug" 3 focus_valid
for back in "DP-4 S1" "DP-3 S2"; do
	serial=${back#* }
	"$SHALEC_BIN" monitor -f "${back% *}" || fail "monitor -f ${back% *} after the replug failed"
	wait_until "the window of $serial has no focus on ${back% *} after the replug" 3 keyboard_on "Dock$serial"
	out=$("$SHALEC_BIN" query -D -d focused)
	[ "$out" = "work-$serial" ] || fail "${back% *} shows desktop '$out' after the replug, not work-$serial"
done
shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish contract_multimonitor
