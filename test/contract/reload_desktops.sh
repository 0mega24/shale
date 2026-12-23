# A reload with the same lines moves nothing, and one with a changed line moves only the sections of that
# line, also while a screen is away. The windows of a dropped section go to one that stays.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	# rd_reload <lua> [moves]: without "moves" the focus history stays.
	rd_reload() {
		rd_history=$("$SHALEC_BIN" query -H)
		workspaces 'profile("default", {show = {duration_ms = 0}, hide = {duration_ms = 0}, geometry = {duration_ms = 0}}) '"$1"
		[ -n "${2:-}" ] || [ "$("$SHALEC_BIN" query -H)" = "$rd_history" ] ||
			fail "reload_desktops: '$1' changed the focus history"
	}
	# rd_is <desc> <state>: "focused workspace: first screen / second screen / windows", a window as
	# app@workspace-screen, + visible, * focused.
	rd_is() {
		rd_got="$("$SHALEC_BIN" query -D -d focused): $("$SHALEC_BIN" query -D -m HEADLESS-1 2>/dev/null | tr '\n' ' ')/ $(
			"$SHALEC_BIN" query -D -m HEADLESS-2 2>/dev/null | tr '\n' ' ')/ $(
			"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print(*sorted(w["app_id"] + "@" + w["desktop"]["name"] + w["monitor"]["name"][-2:] + "+" * w["visible"] + "*" * w["focused"]
              for w in json.load(sys.stdin)))
')"
		[ "$rd_got" = "$2" ] || fail "reload_desktops: $1: got '$rd_got', want '$2'"
	}
	# rd_client <app_id> <workspace> <log>
	rd_client() {
		"$SHALEC_BIN" desktop -f "$2" || fail "reload_desktops: focus $2 failed"
		SHALE_HEADLESS_APP_ID="$1" "$HEADLESS_CLIENT_BIN" >"$3" 2>&1 &
		wait_for_mapped_client "$3"
	}
	rd_side='workspace("s1", {"HEADLESS-2", "any"}) workspace("s2", {"HEADLESS-2", "any"})'
	rd_123='for n in ("123"):gmatch(".") do workspace(n, {"HEADLESS-1"}) end '

	# shale-xhc: a bar reads only "subscribe report".
	>"$SUB_OUT"
	"$SHALEC_BIN" subscribe report >"$SUB_OUT" 2>&1 &
	SUB_PID=$!
	subscribe_ready "$SUB_PID"
	rd_reload "$rd_123$rd_side"
	wait_until "reload_desktops: no report with the new workspaces" 3 grep -q '^report .*[a-zA-Z]1[a-zA-Z]2[a-zA-Z]3[mM].*s1.s2' "$SUB_OUT"
	rd_client S HEADLESS-2/s2 "$CLIENT_LOG"
	CLIENT_PID=$!
	rd_client A HEADLESS-1/2 "$CLIENT_LOG2"
	CLIENT_PID2=$!
	"$SHALEC_BIN" node -g sticky=on || fail "reload_desktops: sticky failed"
	rd_client F HEADLESS-1/3 "$CLIENT_LOG3"
	CLIENT_PID3=$!
	"$SHALEC_BIN" node -t floating || fail "reload_desktops: float failed"
	rd_is "start" "3: 1 2 3 / s1 s2 / A@2-1 F@3-1+* S@s2-2+"

	# The layout changes are marks: the same lines send no report between them.
	"$SHALEC_BIN" desktop -l monocle || fail "reload_desktops: monocle failed"
	wait_until "reload_desktops: no report of monocle" 3 grep -q ':LM' "$SUB_OUT"
	rd_reload "$rd_123$rd_side"
	"$SHALEC_BIN" desktop -l tiled || fail "reload_desktops: tiled failed"
	rd_tiled_again() {
		tail -n 1 "$SUB_OUT" | grep -q ':LT'
	}
	wait_until "reload_desktops: no report of tiled" 3 rd_tiled_again
	count_matches "$SUB_OUT" ':LM' 1 || fail "reload_desktops: the same lines sent a report: $(cat "$SUB_OUT")"
	kill "$SUB_PID" 2>/dev/null
	SUB_PID=""
	rd_is "same lines" "3: 1 2 3 / s1 s2 / A@2-1 F@3-1+* S@s2-2+"

	rd_321='for n in ("321"):gmatch(".") do workspace(n, {"HEADLESS-1", "any"}) end '
	rd_reload "$rd_321$rd_side"
	rd_is "another order, and a next choice" "3: 3 2 1 / s1 s2 / A@2-1 F@3-1+* S@s2-2+"
	rd_reload "$rd_123"'workspace("s1", {"HEADLESS-2"}) workspace("s2", {"HEADLESS-1"})'
	rd_is "one line names another screen" "3: 1 2 3 s2 / s1 / A@2-1 F@3-1+* S@s2-1"
	rd_reload "$rd_123$rd_side"
	"$SHALEC_BIN" desktop HEADLESS-2/s2 -f || fail "reload_desktops: show s2 failed"
	"$SHALEC_BIN" desktop -f HEADLESS-1/3 || fail "reload_desktops: focus 3 failed"
	rd_is "and back" "3: 1 2 3 / s1 s2 / A@2-1 F@3-1+* S@s2-2+"

	A=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print({w["app_id"]: w["id"] for w in json.load(sys.stdin)}["A"])')
	rd_reload 'workspace("1", {"HEADLESS-1"}) workspace("3", {"HEADLESS-1"}) '"$rd_side"
	"$SHALEC_BIN" query -T -n "$A" | grep -q '"flags":\["sticky"\]' ||
		fail "reload_desktops: A is not sticky any more"
	"$SHALEC_BIN" query --windows | grep -c '"app_id":"[AFS]"' >/dev/null || fail "reload_desktops: a window is lost"
	"$SHALEC_BIN" node "$A" -d HEADLESS-1/1 || fail "reload_desktops: move A to 1 failed"
	rd_is "a dropped workspace" "3: 1 3 / s1 s2 / A@1-1 F@3-1+* S@s2-2+"

	# A screen is away: the same lines keep what waits for it, new ones apply when it is back.
	remove_monitor
	rd_is "unplugged" "3: 1 3 s1 s2 / / A@1-1 F@3-1+* S@s2-1"
	rd_reload 'workspace("1", {"HEADLESS-1"}) workspace("3", {"HEADLESS-1"}) '"$rd_side"
	rd_is "unplugged, the same lines" "3: 1 3 s1 s2 / / A@1-1 F@3-1+* S@s2-1"
	add_monitor
	rd_is "it is back" "3: 1 3 / s1 s2 / A@1-1 F@3-1+* S@s2-2+"
	remove_monitor
	rd_reload 'workspace("1", {"HEADLESS-1"}) workspace("3", {"HEADLESS-1"}) workspace("s2", {"HEADLESS-2", "any"}) workspace("s3", {"HEADLESS-2", "any"})'
	add_monitor
	rd_is "it is back with new lines" "3: 1 3 / s2 s3 / A@1-1 F@3-1+* S@s2-2+"

	# The workspaces of both screens have the same names: a dock, and a laptop below it.
	rd_dock='monitor("unknown:unknown:HEADLESS-1", {pos = {0, 0}}) monitor("unknown:unknown:HEADLESS-2", {pos = {1280, 0}})
for n in ("1234"):gmatch(".") do workspace(n, {"HEADLESS-1"}, {"HEADLESS-2", "HEADLESS-1"}) end'
	S=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print({w["app_id"]: w["id"] for w in json.load(sys.stdin)}["S"])')
	rd_reload "$rd_dock" moves
	"$SHALEC_BIN" node "$S" -d HEADLESS-2/4 || fail "reload_desktops: move S failed"
	"$SHALEC_BIN" node "$A" -d HEADLESS-1/1 || fail "reload_desktops: move A failed"
	"$SHALEC_BIN" desktop -f HEADLESS-1/3 || fail "reload_desktops: focus 3 failed"
	rd_is "dock" "3: 1 2 3 4 / 1 2 3 4 / A@1-1 F@3-1+* S@4-2"
	remove_monitor
	rd_is "undock" "3: 1 2 3 4 1 2 3 4 / / A@1-1 F@3-1+* S@4-1"
	rd_reload "$rd_dock"
	add_monitor
	rd_is "dock after a reload" "3: 1 2 3 4 / 1 2 3 4 / A@1-1 F@3-1+* S@4-2"

	# Lid closed, dock off: no output is left. Dock on: all is as it was.
	rd_enabled_is() {
		"$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
print(sum(m["enabled"] for m in json.load(sys.stdin)))
' | grep -qx "$1"
	}
	"$SHALEC_BIN" desktop -f HEADLESS-2/4 || fail "reload_desktops: focus side/4 failed"
	"$SHALEC_BIN" monitor HEADLESS-1 --enabled false || fail "reload_desktops: disable failed"
	wait_until "reload_desktops: lid closed" 5 rd_enabled_is 1
	kill -HUP "$SHALE_PID"
	wait_until "reload_desktops: dock off" 5 rd_enabled_is 0
	rd_reload "$rd_dock"
	kill -USR2 "$SHALE_PID"
	wait_until "reload_desktops: dock on" 5 rd_enabled_is 1
	rd_is "dock on" "4: 1 2 3 4 / 1 2 3 4 / A@1-1 F@3-1 S@4-2+*"
	"$SHALEC_BIN" monitor HEADLESS-1 --enabled true || fail "reload_desktops: enable failed"
	wait_until "reload_desktops: lid open" 5 rd_enabled_is 2
	rd_is "lid open" "4: 1 2 3 4 / 1 2 3 4 / A@1-1 F@3-1 S@4-2+*"

	kill "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
	CLIENT_PID3=""
fi
