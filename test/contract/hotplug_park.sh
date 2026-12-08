# shale-bf9.24: unplugging a focused monitor whose role parks moves focus to a live monitor.
# The parked window loses focus and is hidden; a new window opens on the live monitor.
role_parked() {
	"$SHALEC_BIN" query -R --json | grep -q '"name":"park-focus".*"status":"parked"'
}

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	park_monitor=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
m = json.load(sys.stdin)[-1]
i = m["identity"]
print(m["name"], "%s:%s:%s" % (i["make"], i["model"], i["serial"]))
')
	park_name=${park_monitor%% *}
	park_identity=${park_monitor#* }
	"$SHALEC_BIN" group -r park-focus "$park_identity" || fail "group -r park-focus failed"
	"$SHALEC_BIN" group --policy park-focus park || fail "group --policy park-focus park failed"
	"$SHALEC_BIN" monitor -f "$park_name" || fail "monitor -f $park_name failed"
	SHALE_HEADLESS_APP_ID=ParkB "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	# "mapped" can come before the compositor maps ParkB (seen under load, shale-626).
	# A park before the map puts ParkB on the live monitor.
	wait_until "hotplug_park: ParkB never focused on $park_name" 5 focused_has '"app_id":"ParkB"'

	kill -HUP "$SHALE_PID" || fail "hotplug_park: SIGHUP failed"
	wait_until "hotplug_park: role park-focus never parked" 5 role_parked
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
	kill -HUP "$SHALE_PID" || fail "hotplug_park: second SIGHUP failed"
	wait_until "hotplug_park: role park-focus never parked again" 5 role_parked

	kill "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
	live_identity=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
i = json.load(sys.stdin)[0]["identity"]
print("%s:%s:%s" % (i["make"], i["model"], i["serial"]))
')
	"$SHALEC_BIN" group -m park-focus "$live_identity" || fail "hotplug_park: reclaim failed"
fi
