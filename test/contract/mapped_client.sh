# shale-itd: wait_for_mapped_client must ignore a "mapped" line that a previous client left in a
# reused log. A slow fork opens (and truncates) the log late; the subshell sleep stands in for it.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	echo mapped >"$CLIENT_LOG"
	(
		sleep 1
		export SHALE_HEADLESS_APP_ID=StaleLogProbe
		exec "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1
	) &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	"$SHALEC_BIN" query --windows | grep -q '"app_id":"StaleLogProbe"' ||
		fail "mapped_client: helper returned on a stale log before StaleLogProbe mapped"
fi
