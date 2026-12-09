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
	kill -HUP "$SHALE_PID" || fail "last_output: last SIGHUP failed"
	wait_until "last_output: last unplug" 5 lo_enabled_is 0
	# The placeholder stays in query -M, disabled.
	monitor_count_is 1 || fail "last_output: $(monitor_count) monitors with no output"
	wait_until "last_output: window gone with the last output" 3 lo_kept

	kill -USR2 "$SHALE_PID" || fail "last_output: SIGUSR2 failed"
	wait_until "last_output: new output" 5 lo_enabled_is 1
	wait_until "last_output: window gone after the new output" 3 lo_kept

	kill "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null
	CLIENT_PID=""
fi
