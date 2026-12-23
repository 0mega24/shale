# shale-y9w.6: removing every output keeps a placeholder monitor and every client, and a new
# output then serves the session again. SHALE_CHECK_MODEL=1 checks the model at each command.
lo_enabled_count() {
	"$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
print(sum(m["enabled"] for m in json.load(sys.stdin)))
'
}
lo_enabled_is() {
	[ "$(lo_enabled_count)" -eq "$1" ]
}
# lo_on <app_id> <connector>: the window is visible on the enabled monitor of that connector.
lo_on() {
	"$SHALEC_BIN" query -M --json >"$XDG_RUNTIME_DIR/lo_monitors.json"
	"$SHALEC_BIN" query --windows | LO_APP="$1" LO_CONN="$2" \
		LO_MONITORS="$XDG_RUNTIME_DIR/lo_monitors.json" python3 -c '
import json, os, sys
mons = json.load(open(os.environ["LO_MONITORS"]))
want = [m["name"] for m in mons if m["enabled"] and m["connector"] == os.environ["LO_CONN"]]
w = {x["app_id"]: x for x in json.load(sys.stdin)}[os.environ["LO_APP"]]
assert w["visible"] and [w["monitor"]["name"]] == want, (w, want)
'
}

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	SHALE_HEADLESS_APP_ID=LastOut "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	lo_id=$(window_ids_of "$("$SHALEC_BIN" query -T)" | head -n1)
	[ -n "$lo_id" ] || fail "last_output: no window before the unplug"
	lo_kept() {
		window_ids_of "$("$SHALEC_BIN" query -T)" | grep -qx "$lo_id"
	}

	kill -HUP "$SHALE_PID" || fail "last_output: first SIGHUP failed"
	wait_until "last_output: first unplug" 5 lo_enabled_is 1
	wait_until "last_output: focus after the first unplug" 3 focus_valid
	"$SHALEC_BIN" monitor -a lo-spare || fail "last_output: monitor -a failed"
	"$SHALEC_BIN" desktop -f lo-spare || fail "last_output: desktop -f failed"
	kill -HUP "$SHALE_PID" || fail "last_output: last SIGHUP failed"
	wait_until "last_output: last unplug" 5 lo_enabled_is 0
	wait_until "last_output: focus after the last unplug" 3 focus_valid
	# The placeholder stays in query -M, disabled.
	monitor_count_is 1 || fail "last_output: $(monitor_count) monitors with no output"
	# The shown desktop leaves with no screen: the other one is the shown one then.
	"$SHALEC_BIN" desktop lo-spare -r || fail "last_output: desktop -r failed with no screen"
	wait_until "last_output: window gone with the last output" 3 lo_kept
	# A window that opens with no screen waits for one: then it has the keyboard (shale-abk6.7).
	SHALE_HEADLESS_APP_ID=Dark "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"
	keyboard_on none || fail "last_output: Dark has the keyboard with no screen"

	kill -USR2 "$SHALE_PID" || fail "last_output: SIGUSR2 failed"
	wait_until "last_output: new output" 5 lo_enabled_is 1
	wait_until "last_output: window gone after the new output" 3 lo_kept
	wait_until "last_output: Dark has no focus after the new output" 3 keyboard_on Dark
	kill "$CLIENT_PID2" 2>/dev/null
	wait "$CLIENT_PID2" 2>/dev/null
	CLIENT_PID2=""
	wait_until "last_output: LastOut has no focus after the new output" 3 keyboard_on LastOut

	kill "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null
	CLIENT_PID=""

	# shale-lee: the output that comes after zero outputs has a new identity. Headless names
	# take the lowest free number, so HEADLESS-1 is disabled (not destroyed) first and comes
	# back after HEADLESS-2, the placeholder, is gone.
	add_monitor
	lo_side=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
print([m["name"] for m in json.load(sys.stdin) if m["connector"] == "HEADLESS-2"][0])
')
	"$SHALEC_BIN" monitor -f "$lo_side" || fail "last_output: monitor -f $lo_side failed"
	SHALE_HEADLESS_APP_ID=Stranded "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"
	"$SHALEC_BIN" monitor HEADLESS-1 --enabled false || fail "last_output: disable failed"
	wait_until "last_output: disable" 5 lo_enabled_is 1
	kill -HUP "$SHALE_PID" || fail "last_output: SIGHUP of HEADLESS-2 failed"
	wait_until "last_output: unplug of HEADLESS-2" 5 lo_enabled_is 0
	"$SHALEC_BIN" monitor HEADLESS-1 --enabled true || fail "last_output: enable failed"
	wait_until "last_output: window stranded on the placeholder" 5 lo_on Stranded HEADLESS-1
	wait_until "last_output: Stranded has no focus on HEADLESS-1" 3 keyboard_on Stranded

	# The placeholder's own output comes back and takes its desktop home (#95).
	kill -USR2 "$SHALE_PID" || fail "last_output: SIGUSR2 for HEADLESS-2 failed"
	wait_until "last_output: window not home on HEADLESS-2" 5 lo_on Stranded HEADLESS-2
	wait_until "last_output: focus after the return" 3 focus_valid

	kill "$CLIENT_PID2" 2>/dev/null
	wait "$CLIENT_PID2" 2>/dev/null
	CLIENT_PID2=""
fi
