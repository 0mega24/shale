# A reload with the same lines moves nothing, and one with a changed line moves only the subspaces of that
# line, also while a monitor is away. The windows of a dropped subspace go to one that stays.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	rd_reload() { # rd_reload <lua>
		workspaces 'profile("default", {show = {duration_ms = 0}, hide = {duration_ms = 0}, geometry = {duration_ms = 0}}) '"$1"
	}
	# rd_is <desc> <state>: "focused workspace: first monitor / second monitor / windows", a window as
	# app@workspace-monitor, + visible, * focused.
	rd_is() {
		rd_got=$(state '
print(s.focused("subspace") + ":", *s.names("HEADLESS-1"), "/", *s.names("HEADLESS-2"), "/", *sorted(
    w["app_id"] + "@" + w["subspace"]["name"] + (w["monitor"]["name"] or "")[-2:] + "+" * w["visible"] + "*" * w["focused"] for w in windows))')
		[ "$rd_got" = "$2" ] || fail "reload_subspaces: $1: got '$rd_got', want '$2'"
	}
	rd_id() { # rd_id <app_id>
		state 'print(*[w["id"] for w in windows if w["app_id"] == args[0]])' "$1"
	}
	# rd_client <app_id> <workspace> <log>
	rd_client() {
		"$SHALEC_BIN" subspace -f "$2" || fail "reload_subspaces: focus $2 failed"
		SHALE_HEADLESS_APP_ID="$1" "$HEADLESS_CLIENT_BIN" >"$3" 2>&1 &
		wait_for_mapped_client "$3"
	}
	rd_side='workspace("s1", {"HEADLESS-2", "any"}) workspace("s2", {"HEADLESS-2", "any"})'
	rd_123='for n in ("123"):gmatch(".") do workspace(n, {"HEADLESS-1"}) end '

	rd_reload "$rd_123$rd_side"
	rd_client S HEADLESS-2/s2 "$CLIENT_LOG"
	CLIENT_PID=$!
	rd_client A HEADLESS-1/2 "$CLIENT_LOG2"
	CLIENT_PID2=$!
	"$SHALEC_BIN" node -g marked=on || fail "reload_subspaces: marked failed"
	rd_client F HEADLESS-1/3 "$CLIENT_LOG3"
	CLIENT_PID3=$!
	"$SHALEC_BIN" node -t floating || fail "reload_subspaces: float failed"
	rd_is "start" "3: 1 2 3 / s1 s2 / A@2-1 F@3-1+* S@s2-2+"

	rd_reload "$rd_123$rd_side"
	rd_is "same lines" "3: 1 2 3 / s1 s2 / A@2-1 F@3-1+* S@s2-2+"

	rd_321='for n in ("321"):gmatch(".") do workspace(n, {"HEADLESS-1", "any"}) end '
	rd_reload "$rd_321$rd_side"
	rd_is "another order, and a next choice" "3: 3 2 1 / s1 s2 / A@2-1 F@3-1+* S@s2-2+"
	rd_reload "$rd_123"'workspace("s1", {"HEADLESS-2"}) workspace("s2", {"HEADLESS-1"})'
	rd_is "one line names another monitor" "3: 1 2 3 s2 / s1 / A@2-1 F@3-1+* S@s2-1"
	rd_reload "$rd_123$rd_side"
	"$SHALEC_BIN" subspace HEADLESS-2/s2 -f || fail "reload_subspaces: show s2 failed"
	"$SHALEC_BIN" subspace -f HEADLESS-1/3 || fail "reload_subspaces: focus 3 failed"
	rd_is "and back" "3: 1 2 3 / s1 s2 / A@2-1 F@3-1+* S@s2-2+"

	A=$(rd_id A)
	rd_reload 'workspace("1", {"HEADLESS-1"}) workspace("3", {"HEADLESS-1"}) '"$rd_side"
	"$SHALEC_BIN" query -T -n "$A" | grep -q '"flags":\["marked"\]' ||
		fail "reload_subspaces: A is not marked any more"
	"$SHALEC_BIN" node "$A" -w HEADLESS-1/1 || fail "reload_subspaces: move A to 1 failed"
	rd_is "a dropped workspace" "3: 1 3 / s1 s2 / A@1-1 F@3-1+* S@s2-2+"

	# A monitor is away: the same lines keep what waits for it, new ones apply when it is back.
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

	# The workspaces of both monitors have the same names: a dock, and a laptop below it.
	rd_dock='monitor("unknown:unknown:HEADLESS-1", {pos = {0, 0}}) monitor("unknown:unknown:HEADLESS-2", {pos = {1280, 0}})
for n in ("1234"):gmatch(".") do workspace(n, {"HEADLESS-1"}, {"HEADLESS-2", "HEADLESS-1"}) end'
	S=$(rd_id S)
	rd_reload "$rd_dock"
	"$SHALEC_BIN" node "$S" -w HEADLESS-2/4 || fail "reload_subspaces: move S failed"
	"$SHALEC_BIN" node "$A" -w HEADLESS-1/1 || fail "reload_subspaces: move A failed"
	"$SHALEC_BIN" subspace -f HEADLESS-1/3 || fail "reload_subspaces: focus 3 failed"
	rd_is "dock" "3: 1 2 3 4 / 1 2 3 4 / A@1-1 F@3-1+* S@4-2"
	remove_monitor
	rd_is "undock" "3: 1 2 3 4 1 2 3 4 / / A@1-1 F@3-1+* S@4-1"
	rd_reload "$rd_dock"
	add_monitor
	rd_is "dock after a reload" "3: 1 2 3 4 / 1 2 3 4 / A@1-1 F@3-1+* S@4-2"

	# Lid closed, dock off: no output is left. Dock on: all is as it was.
	"$SHALEC_BIN" subspace -f HEADLESS-2/4 || fail "reload_subspaces: focus side/4 failed"
	"$SHALEC_BIN" monitor HEADLESS-1 --enabled false || fail "reload_subspaces: disable failed"
	wait_for_monitor_count 1 "reload_subspaces: lid closed"
	kill -HUP "$SHALE_PID"
	wait_for_monitor_count 0 "reload_subspaces: dock off"
	rd_reload "$rd_dock"
	kill -USR2 "$SHALE_PID"
	wait_for_monitor_count 1 "reload_subspaces: dock on"
	rd_is "dock on" "4: / 1 2 3 4 / A@1 F@3 S@4-2+*"
	"$SHALEC_BIN" monitor HEADLESS-1 --enabled true || fail "reload_subspaces: enable failed"
	wait_for_monitor_count 2 "reload_subspaces: lid open"
	rd_is "lid open" "4: 1 2 3 4 / 1 2 3 4 / A@1-1 F@3-1 S@4-2+*"

	kill "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
	CLIENT_PID3=""
fi
