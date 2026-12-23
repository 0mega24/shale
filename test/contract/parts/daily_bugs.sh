# Regression for the daily-use reports from 2026-10-15. Use real surfaces,
# command-target syntax (as sent by Quickshell). contract/stream.py has what the stream says then.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	workspaces 'for _, n in ipairs{"main", "daily-bugs-a", "daily-bugs-b"} do workspace(n, {"any"}) end'
	original_subspace=$("$SHALEC_BIN" query --subspaces -w focused)
	"$SHALEC_BIN" subspace -f daily-bugs-a || fail "focus daily-bugs-a"
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_until "daily bug window never reached the tree" 5 windowed_count_is 1
	daily_node=$("$SHALEC_BIN" query -N -n focused)
	"$SHALEC_BIN" node -t floating || fail "float daily bug window"
	"$SHALEC_BIN" node -w daily-bugs-b || fail "transfer floating window to inactive workspace"
	"$SHALEC_BIN" query --windows -w daily-bugs-b | python3 -c '
import json, sys
windows = json.load(sys.stdin)
assert len(windows) == 1, windows
assert windows[0]["state"] == "floating", windows
assert not windows[0]["visible"], windows
' || fail "floating transfer must preserve state, membership and visibility"
	"$SHALEC_BIN" node "$daily_node" -f || fail "focus floating window by command target"
	out=$("$SHALEC_BIN" query --subspaces -w focused)
	[ "$out" = daily-bugs-b ] || fail "floating window focus must activate its workspace, got '$out'"
	"$SHALEC_BIN" query --windows -w daily-bugs-b | python3 -c '
import json, sys
windows = json.load(sys.stdin)
assert windows[0]["visible"] and windows[0]["focused"], windows
' || fail "focused floating window must be visible and active"
	# Restore to tiled, hide the workspace, and focus its window again.
	"$SHALEC_BIN" node -t tiled || fail "restore daily bug window to tiled"
	"$SHALEC_BIN" subspace focused/daily-bugs-a -f || fail "Quickshell-style qualified subspace target"
	out=$("$SHALEC_BIN" query --subspaces -w focused)
	[ "$out" = daily-bugs-a ] || fail "qualified subspace target ignored, got '$out'"
	"$SHALEC_BIN" node "$daily_node" -f || fail "focus tiled window on inactive workspace"
	out=$("$SHALEC_BIN" query --subspaces -w focused)
	[ "$out" = daily-bugs-b ] || fail "tiled window focus must activate its workspace, got '$out'"
	kill "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null || true
	CLIENT_PID=""
	b_empty() {
		[ "$("$SHALEC_BIN" query --windows -w daily-bugs-b)" = '[]' ]
	}
	wait_until "daily-bugs-b still has windows after the client exited" 5 b_empty
	"$SHALEC_BIN" subspace -f "$original_subspace" || fail "restore original workspace"
fi
