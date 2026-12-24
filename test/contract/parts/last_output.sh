# shale-y9w.6: removing every output keeps a placeholder monitor and every client, and a new
# output then serves the session again. SHALE_CHECK_MODEL=1 checks the model at each command.
# lo_on <app_id> <connector>: the window is visible on that connected monitor.
lo_on() {
	state '
w, = (w for w in windows if w["app_id"] == args[0])
assert w["visible"] and w["monitor"] in monitors and w["monitor"]["connector"] == args[1], w' "$@"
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

	remove_monitor
	"$SHALEC_BIN" subspace -f 2 || fail "last_output: subspace -f failed"
	remove_monitor
	# The placeholder stays, and is not connected.
	state 'assert len(s.monitors) == 1, s.monitors' || fail "last_output: the monitors with no output"
	# The file drops the shown workspace with no monitor: the other one is the shown one then.
	workspaces 'workspace("1", {"any"})'
	wait_until "last_output: window gone with the last output" 3 lo_kept
	# A window that opens with no monitor waits for one: then it has the keyboard (shale-abk6.7).
	SHALE_HEADLESS_APP_ID=Dark "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"
	keyboard_on none || fail "last_output: Dark has the keyboard with no monitor"

	add_monitor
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
	workspaces 'workspace("1", {"HEADLESS-1"}, {"HEADLESS-2", "any"})'
	"$SHALEC_BIN" monitor -f HEADLESS-2 || fail "last_output: monitor -f HEADLESS-2 failed"
	SHALE_HEADLESS_APP_ID=Stranded "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"
	"$SHALEC_BIN" monitor HEADLESS-1 --enabled false || fail "last_output: disable failed"
	wait_for_monitor_count 1 "last_output: disable"
	remove_monitor
	"$SHALEC_BIN" monitor HEADLESS-1 --enabled true || fail "last_output: enable failed"
	wait_until "last_output: window stranded on the placeholder" 5 lo_on Stranded HEADLESS-1
	wait_until "last_output: Stranded has no focus on HEADLESS-1" 3 keyboard_on Stranded

	# The placeholder's own output comes back and takes its subspace home (#95).
	add_monitor
	wait_until "last_output: window not home on HEADLESS-2" 5 lo_on Stranded HEADLESS-2

	kill "$CLIENT_PID2" 2>/dev/null
	wait "$CLIENT_PID2" 2>/dev/null
	CLIENT_PID2=""
fi
