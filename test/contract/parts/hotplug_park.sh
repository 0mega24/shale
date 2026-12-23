# shale-bf9.24: when a focused monitor is unplugged and its workspace is only for that one, the focus
# goes to a live monitor. The parked window loses it and is hidden; a new one opens on the live monitor.
side_parked() {
	"$SHALEC_BIN" query -W | grep -q '"name":"side".*"status":"parked"'
}

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	workspaces 'workspace("base", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})'
	park_name=$("$SHALEC_BIN" query -M | tail -n1)
	"$SHALEC_BIN" monitor -f "$park_name" || fail "monitor -f $park_name failed"
	SHALE_HEADLESS_APP_ID=ParkB "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"

	kill -HUP "$SHALE_PID" || fail "hotplug_park: SIGHUP failed"
	wait_until "hotplug_park: side never parked" 5 side_parked
	out=$("$SHALEC_BIN" query -M -m focused)
	[ "$out" != "$park_name" ] || fail "hotplug_park: focus stayed on parked monitor $park_name"

	SHALE_HEADLESS_APP_ID=ParkD "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"
	park_windows_ok() {
		"$SHALEC_BIN" query --windows | PARK_NAME="$park_name" python3 -c '
import json, os, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}
b, d = w["ParkB"], w["ParkD"]
assert not b["focused"] and not b["visible"], b
assert d["focused"] and d["visible"] and d["monitor"]["name"] != os.environ["PARK_NAME"], d
'
	}
	wait_until "hotplug_park: windows after park" 3 park_windows_ok
	wait_until "hotplug_park: focus after park" 3 focus_valid

	# The parked monitor comes back with its windows shown, then parks again for the cleanup.
	kill -USR2 "$SHALE_PID" || fail "hotplug_park: SIGUSR2 failed"
	park_replug_ok() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}
assert w["ParkB"]["visible"], w["ParkB"]
'
	}
	wait_until "hotplug_park: replug" 3 park_replug_ok
	wait_until "hotplug_park: focus after replug" 3 focus_valid
	kill -HUP "$SHALE_PID" || fail "hotplug_park: second SIGHUP failed"
	wait_until "hotplug_park: side never parked again" 5 side_parked

	# A blank monitor that has the focus keeps it when somebody asks for the parked workspace.
	workspaces 'workspace("base", {"any"})'
	add_monitor
	add_monitor
	workspaces 'workspace("base", {"HEADLESS-1"}) workspace("side", {"HEADLESS-3"})'
	"$SHALEC_BIN" monitor -f HEADLESS-2 || fail "hotplug_park: focus of the blank monitor failed"
	kill -HUP "$SHALE_PID" || fail "hotplug_park: third SIGHUP failed"
	wait_until "hotplug_park: side never parked beside a blank monitor" 5 side_parked
	EXPECT_FAIL_CONTAINS='monitor has no output'
	expect_fail "hotplug_park: a parked workspace" "$SHALEC_BIN" subspace -f side
	out=$("$SHALEC_BIN" query -M -m focused)
	[ "$out" = HEADLESS-2 ] || fail "hotplug_park: the focus went from the blank monitor to '$out'"
	workspaces 'workspace("base", {"any"})'
	remove_monitor

	kill "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
fi
