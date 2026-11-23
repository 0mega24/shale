# shale-bf9.25: unplugging a focused monitor whose role collapses hides its windows on the
# destination, keeps floating windows inside the destination and moves focus to a visible window.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	collapse_monitor=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
m = json.load(sys.stdin)[-1]
i = m["identity"]
print(m["name"], "%s:%s:%s" % (i["make"], i["model"], i["serial"]))
')
	collapse_name=${collapse_monitor%% *}
	collapse_identity=${collapse_monitor#* }
	"$SHALEC_BIN" group -r collapse-focus "$collapse_identity" || fail "group -r collapse-focus failed"
	"$SHALEC_BIN" group --policy collapse-focus collapse || fail "group --policy collapse failed"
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
	i=0
	until "$SHALEC_BIN" query --windows | python3 -c '
import json, subprocess, sys
mon = json.loads(subprocess.check_output([sys.argv[1], "query", "-M", "--json"]))[0]
r = mon["rectangle"]
w = {x["app_id"]: x for x in json.load(sys.stdin)}
b, f = w["CollapseB"], w["CollapseF"]
assert not b["visible"] and not f["visible"], (b, f)
fr = f["rectangle"]
assert r["x"] <= fr["x"] and fr["x"] + fr["width"] <= r["x"] + r["width"], (r, f)
assert w["CollapseA"]["focused"] and w["CollapseA"]["visible"], w["CollapseA"]
' "$SHALEC_BIN" 2>"$XDG_RUNTIME_DIR/collapse.err"; do
		i=$((i + 1))
		[ "$i" -gt 30 ] && { fail "hotplug_collapse: $(tail -1 "$XDG_RUNTIME_DIR/collapse.err")"; break; }
		sleep 0.1
	done

	# The replugged monitor shows the collapsed desktop again, then collapses again for the cleanup.
	add_monitor
	i=0
	until "$SHALEC_BIN" query --windows | python3 -c '
import json, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}
assert w["CollapseB"]["visible"], w["CollapseB"]
' 2>"$XDG_RUNTIME_DIR/collapse.err"; do
		i=$((i + 1))
		[ "$i" -gt 30 ] && { fail "hotplug_collapse: replug: $(tail -1 "$XDG_RUNTIME_DIR/collapse.err")"; break; }
		sleep 0.1
	done
	remove_monitor

	kill "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
	CLIENT_PID3=""
	live_identity=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
i = json.load(sys.stdin)[0]["identity"]
print("%s:%s:%s" % (i["make"], i["model"], i["serial"]))
')
	# Ends the collapse, so a later monitor with this identity is not restored.
	"$SHALEC_BIN" group -m collapse-focus "$live_identity" || fail "hotplug_collapse: reclaim failed"
fi
