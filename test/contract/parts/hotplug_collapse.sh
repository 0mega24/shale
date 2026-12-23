# shale-bf9.25: a focused monitor is unplugged and its windows go to another one. They are hidden there,
# a floating one is inside its new monitor, and the focus moves to a visible window.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	workspaces 'workspace("base", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2", "any"})'
	collapse_name=$("$SHALEC_BIN" query -M | tail -n1)
	base_name=$("$SHALEC_BIN" query -M | head -n1)
	"$SHALEC_BIN" monitor -f "$base_name" || fail "monitor -f $base_name failed"
	SHALE_HEADLESS_APP_ID=CollapseA "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
	CLIENT_PID3=$!
	wait_for_mapped_client "$CLIENT_LOG3"
	"$SHALEC_BIN" monitor -f "$collapse_name" || fail "monitor -f $collapse_name failed"
	SHALE_HEADLESS_APP_ID=CollapseB "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	SHALE_HEADLESS_APP_ID=CollapseF "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"
	"$SHALEC_BIN" node -t floating || fail "hotplug_collapse: float CollapseF failed"

	remove_monitor
	collapse_windows_ok() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, subprocess, sys
mon = json.loads(subprocess.check_output([sys.argv[1], "query", "-M", "--json"]))[0]
r = mon["rectangle"]
w = {x["app_id"]: x for x in json.load(sys.stdin)}
b, f = w["CollapseB"], w["CollapseF"]
assert not b["visible"] and not f["visible"], (b, f)
fr = f["rectangle"]
assert r["x"] <= fr["x"] and fr["x"] + fr["width"] <= r["x"] + r["width"], (r, f)
assert w["CollapseA"]["focused"] and w["CollapseA"]["visible"], w["CollapseA"]
' "$SHALEC_BIN"
	}
	wait_until "hotplug_collapse" 3 collapse_windows_ok

	# The replugged monitor shows the collapsed subspace again, then collapses again for the cleanup.
	add_monitor
	collapse_replug_ok() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}
assert w["CollapseB"]["visible"], w["CollapseB"]
'
	}
	wait_until "hotplug_collapse: replug" 3 collapse_replug_ok
	remove_monitor

	kill "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
	CLIENT_PID3=""
fi
