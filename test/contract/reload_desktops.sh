# shale-h5c: a reload touches the desktops of an output only when its monitor() desktop list changed.
# Then the list matches by name, windows of a dropped desktop go to the one before it, and the
# desktops of an unplugged output stay, with roles and after zero outputs too.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	rd_base=$("$SHALEC_BIN" query -M | head -n1)
	rd_side=$("$SHALEC_BIN" query -M | tail -n1)
	rd_mark=0
	rd_lua=""

	# rd_reload <base list> <side list> [moves: the focus moves]
	rd_reload() {
		rd_mark=$((rd_mark + 1))
		mkdir -p "$XDG_CONFIG_HOME/shale"
		printf 'config("easymotion.font", "rd-%s")\nprofile("default", {show = {duration_ms = 0}, hide = {duration_ms = 0}, geometry = {duration_ms = 0}})\nmonitor("unknown:unknown:HEADLESS-1", {desktop = {%s}})\nmonitor("unknown:unknown:HEADLESS-2", {desktop = {%s}})\n%s\n' \
			"$rd_mark" "$1" "$2" "$rd_lua" >"$XDG_CONFIG_HOME/shale/init.lua"
		rd_history=$("$SHALEC_BIN" query -H)
		kill -USR1 "$SHALE_PID"
		wait_until "reload_desktops: reload $rd_mark not applied" 5 rd_reloaded
		[ -n "${3:-}" ] || [ "$("$SHALEC_BIN" query -H)" = "$rd_history" ] ||
			fail "reload_desktops: reload $rd_mark changed the focus history"
	}
	rd_reloaded() {
		[ "$("$SHALEC_BIN" config easymotion.font)" = "rd-$rd_mark" ]
	}
	# rd_is <desc> <state>: "focused desktop: base ring / side ring / windows", a window as
	# app@desktop, + visible, * focused.
	rd_is() {
		rd_got="$("$SHALEC_BIN" query -D -d focused): $("$SHALEC_BIN" query -D -m "$rd_base" 2>/dev/null | tr '\n' ' ')/ $(
			"$SHALEC_BIN" query -D -m "$rd_side" 2>/dev/null | tr '\n' ' ')/ $(
			"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print(*sorted(w["app_id"] + "@" + w["desktop"]["name"] + "+" * w["visible"] + "*" * w["focused"]
              for w in json.load(sys.stdin)))
')"
		[ "$rd_got" = "$2" ] || fail "reload_desktops: $1: got '$rd_got', want '$2'"
	}
	# rd_client <app_id> <desktop> <log>
	rd_client() {
		"$SHALEC_BIN" desktop -f "$2" || fail "reload_desktops: focus $2 failed"
		SHALE_HEADLESS_APP_ID="$1" "$HEADLESS_CLIENT_BIN" >"$3" 2>&1 &
		wait_for_mapped_client "$3"
	}

	# shale-xhc: a bar reads only "subscribe report".
	>"$SUB_OUT"
	"$SHALEC_BIN" subscribe report >"$SUB_OUT" 2>&1 &
	SUB_PID=$!
	subscribe_ready "$SUB_PID"
	rd_reload '"1", "2", "3"' '"s1", "s2"'
	wait_until "reload_desktops: no report with the new desktops" 3 grep -q '^report .*[a-zA-Z]1[a-zA-Z]2[a-zA-Z]3m.*s1.s2' "$SUB_OUT"
	rd_client S "$rd_side/s2" "$CLIENT_LOG"
	CLIENT_PID=$!
	rd_client A "$rd_base/2" "$CLIENT_LOG2"
	CLIENT_PID2=$!
	"$SHALEC_BIN" node -g sticky=on || fail "reload_desktops: sticky failed"
	rd_client F "$rd_base/3" "$CLIENT_LOG3"
	CLIENT_PID3=$!
	"$SHALEC_BIN" node -t floating || fail "reload_desktops: float failed"
	rd_is "start" "3: 1 2 3 / s1 s2 / A@2 F@3+* S@s2+"

	# The layout changes are marks: the same list sends no report between them.
	"$SHALEC_BIN" desktop -l monocle || fail "reload_desktops: monocle failed"
	wait_until "reload_desktops: no report of monocle" 3 grep -q ':LM' "$SUB_OUT"
	rd_reload '"1", "2", "3"' '"s1", "s2"'
	"$SHALEC_BIN" desktop -l tiled || fail "reload_desktops: tiled failed"
	rd_tiled_again() {
		tail -n 1 "$SUB_OUT" | grep -q ':LT'
	}
	wait_until "reload_desktops: no report of tiled" 3 rd_tiled_again
	count_matches "$SUB_OUT" ':LM' 1 || fail "reload_desktops: the same list sent a report: $(cat "$SUB_OUT")"
	kill "$SUB_PID" 2>/dev/null
	SUB_PID=""
	rd_is "same list" "3: 1 2 3 / s1 s2 / A@2 F@3+* S@s2+"

	"$SHALEC_BIN" monitor "$rd_base" -a extra || fail "reload_desktops: add failed"
	"$SHALEC_BIN" desktop -f "$rd_base/1" -n one || fail "reload_desktops: rename failed"
	"$SHALEC_BIN" desktop "$rd_side/s1" -r || fail "reload_desktops: remove failed"
	"$SHALEC_BIN" desktop -f "$rd_base/3" || fail "reload_desktops: focus 3 failed"
	rd_reload '"1", "2", "3"' '"s1", "s2"'
	rd_is "same list after IPC changes" "3: one 2 3 extra / s2 / A@2 F@3+* S@s2+"

	rd_reload '"3", "4", "1"' '"s1", "s2"'
	rd_is "new list, a hidden desktop goes" "3: 3 4 1 / s2 / A@3+ F@3+* S@s2+"
	rd_reload '"4", "5", "1"' '"s1", "s2"'
	rd_is "the shown desktop goes" "4: 4 5 1 / s2 / A@4+ F@4+* S@s2+"
	A=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print({w["app_id"]: w["id"] for w in json.load(sys.stdin)}["A"])')
	"$SHALEC_BIN" node "$A" -d "$rd_base/1" || fail "reload_desktops: move A failed"
	rd_reload '"4", "5"' '"s1", "s2"'
	rd_is "windows go to the desktop before" "4: 4 5 / s2 / A@5 F@4+* S@s2+"
	"$SHALEC_BIN" query -T -n "$A" | grep -q '"flags":\["sticky"\]' ||
		fail "reload_desktops: A is not sticky any more"

	"$SHALEC_BIN" monitor "$rd_base" -a empty || fail "reload_desktops: add empty failed"
	"$SHALEC_BIN" desktop -f "$rd_base/empty" || fail "reload_desktops: focus empty failed"
	rd_reload '"5", "4"' '"s1", "s2"' moves
	rd_is "the shown empty desktop goes" "5: 5 4 / s2 / A@5+* F@4 S@s2+"
	"$SHALEC_BIN" desktop -f "$rd_base/4" || fail "reload_desktops: focus 4 failed"

	remove_monitor
	rd_reload '"6", "4", "5"' '"s2", "s3"'
	rd_is "unplugged output" "4: 6 4 5 s2 / / A@5 F@4+* S@s2"
	add_monitor
	rd_is "it returns with its new list" "4: 6 4 5 / s2 s3 / A@5 F@4+* S@s2+"
	"$SHALEC_BIN" monitor "$rd_side" -a sx || fail "reload_desktops: add sx failed"
	remove_monitor
	rd_reload '"6", "4", "5"' '"s2", "s3"'
	add_monitor
	rd_is "it returns with the same list" "4: 6 4 5 / s2 s3 sx / A@5 F@4+* S@s2+"

	"$SHALEC_BIN" node "$A" -d "$rd_base/4" || fail "reload_desktops: move A to 4 failed"
	"$SHALEC_BIN" desktop -f "$rd_base/6" || fail "reload_desktops: focus 6 failed"
	rd_reload '"6", "5"' '"s2", "s3"' moves
	rd_is "windows come to the shown empty desktop" "6: 6 5 / s2 s3 sx / A@6+* F@6+ S@s2+"

	# rd_s_on <desc> <monitor>: S is on this monitor; both have the same desktop names.
	rd_s_on() {
		rd_got=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print({w["app_id"]: w["monitor"]["name"] for w in json.load(sys.stdin)}["S"])')
		[ "$rd_got" = "$2" ] || fail "reload_desktops: $1: S is on '$rd_got', want '$2'"
	}

	# Docking: the laptop parks, the dock collapses onto it, and both have the same list.
	rd_lua='monitor("unknown:unknown:HEADLESS-1", {pos = {0, 0}})
monitor("unknown:unknown:HEADLESS-2", {pos = {1280, 0}})
role("laptop", {identity = "unknown:unknown:HEADLESS-1", policy = "park"})
role("primary", {identity = "unknown:unknown:HEADLESS-2", policy = "collapse", fallback = "laptop"})
for i = 1, 4 do group("g" .. i, {laptop = tostring(i), primary = tostring(5 - i)}) end'
	rd_four='"1", "2", "3", "4"'
	S=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print({w["app_id"]: w["id"] for w in json.load(sys.stdin)}["S"])')
	"$SHALEC_BIN" desktop "$rd_side/sx" -r || fail "reload_desktops: remove sx failed"
	rd_reload "$rd_four" "$rd_four" moves
	"$SHALEC_BIN" desktop -f "$rd_base/1" || fail "reload_desktops: focus base/1 failed"
	"$SHALEC_BIN" node "$S" -d "$rd_side/4" || fail "reload_desktops: move S failed"
	rd_is "dock" "1: 1 2 3 4 / 1 2 3 4 / A@1+* F@1+ S@4"
	remove_monitor
	rd_is "undock" "1: 1 2 3 4 1 2 3 4 / / A@1+* F@1+ S@1+"
	rd_reload '"1", "2", "3"' '"1", "2", "3"'
	add_monitor
	rd_is "dock with a shorter list" "1: 1 2 3 / 1 2 3 / A@1+* F@1+ S@3"
	rd_s_on "dock with a shorter list" "$rd_side"

	"$SHALEC_BIN" monitor "$rd_base" -s "$rd_side" || fail "reload_desktops: swap failed"
	rd_reload "$rd_four" "$rd_four" moves
	rd_is "swapped rings, new list" "1: 1 2 3 4 / 1 2 3 4 / A@1+* F@1+ S@3"
	"$SHALEC_BIN" monitor "$rd_base" -s "$rd_side" || fail "reload_desktops: swap back failed"

	# Lid closed, dock off: no output is left. Dock on: the dock has its own desktops first and
	# shows its last one; the laptop's windows are on the dock's desktops of their groups.
	rd_enabled_is() {
		"$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
print(sum(m["enabled"] for m in json.load(sys.stdin)))
' | grep -qx "$1"
	}
	"$SHALEC_BIN" desktop -f "$rd_side/3" || fail "reload_desktops: focus side/3 failed"
	"$SHALEC_BIN" monitor "$rd_base" --enabled false || fail "reload_desktops: disable failed"
	wait_until "reload_desktops: lid closed" 5 rd_enabled_is 1
	kill -HUP "$SHALE_PID"
	wait_until "reload_desktops: dock off" 5 rd_enabled_is 0
	kill -USR2 "$SHALE_PID"
	wait_until "reload_desktops: dock on" 5 rd_enabled_is 1
	rd_base=HEADLESS-1 # the first monitor had the name "Monitor"; the next one is new
	rd_is "dock on" "3: / 1 2 3 4 1 2 3 4 / A@4 F@4 S@3+*"
	"$SHALEC_BIN" monitor HEADLESS-1 --enabled true || fail "reload_desktops: enable failed"
	wait_until "reload_desktops: lid open" 5 rd_enabled_is 2
	rd_is "lid open" "3: 1 2 3 4 / 1 2 3 4 / A@1+ F@1+ S@3+*"

	# No home tag is left: swapped rings take a new list, and the next plain dock cycle shows the
	# last desktop of the dock.
	"$SHALEC_BIN" monitor "$rd_base" -s "$rd_side" || fail "reload_desktops: swap failed"
	rd_reload "$rd_four"', "5"' "$rd_four"', "5"' moves
	rd_is "swap after zero outputs" "3: 1 2 3 4 5 / 1 2 3 4 5 / A@1+ F@1+ S@3+*"
	"$SHALEC_BIN" monitor "$rd_base" -s "$rd_side" || fail "reload_desktops: swap back failed"
	"$SHALEC_BIN" node "$S" -d "$rd_side/2" || fail "reload_desktops: move S to 2 failed"
	"$SHALEC_BIN" desktop -f "$rd_side/2" || fail "reload_desktops: focus side/2 failed"
	remove_monitor
	add_monitor
	rd_is "next plain dock cycle" "1: 1 2 3 4 5 / 1 2 3 4 5 / A@1+* F@1+ S@2+"

	kill "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
	CLIENT_PID3=""
fi
