# overview subject: opening without windows is an error; with a committed
# toplevel it creates and tears down the retained preview scene idempotently.
for bad in "--mode gird" "--filter app" "--layout rows"; do
	# shellcheck disable=SC2086 # each case is option and value
	EXPECT_FAIL_CONTAINS="not one of" expect_fail "overview open $bad" "$SHALEC_BIN" overview open $bad
done
EXPECT_FAIL_CONTAINS="no eligible windows"
expect_fail "overview open without windows" "$SHALEC_BIN" overview open

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"

	"$SHALEC_BIN" overview open || fail "overview open failed"
	"$SHALEC_BIN" overview open || fail "overview open was not idempotent"
	"$SHALEC_BIN" overview close || fail "overview close failed"
	"$SHALEC_BIN" overview close || fail "overview close was not idempotent"
	"$SHALEC_BIN" overview toggle || fail "overview toggle open failed"
	"$SHALEC_BIN" overview toggle || fail "overview toggle close failed"
	"$SHALEC_BIN" overview open --mode expose --layout natural \
		--filter current-desktop || fail "natural expose open failed"
	"$SHALEC_BIN" overview close || fail "natural expose close failed"
	# Close animates (~200 ms) and has no observable end state, so wait out its time.
	# Let close finish so the next command validates a fresh switch session,
	# rather than intentionally reversing the in-flight transition.
	sleep 0.3
	"$SHALEC_BIN" overview open --mode switch --layout grid --reverse ||
		fail "reverse switch open failed"
	"$SHALEC_BIN" overview close || fail "switch close failed"
	# Same animation wait as above: close has no observable end state.
	sleep 0.3
	"$SHALEC_BIN" overview open --mode workspaces ||
		fail "workspace carousel open failed"
	"$SHALEC_BIN" overview close || fail "workspace carousel close failed"

	kill "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null || true
	CLIENT_PID=""
fi
