# Regression for the daily-use reports from 2026-10-15. Use real surfaces,
# command-target syntax (as sent by Quickshell), and report subscriptions.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	original_desktop=$("$SHALEC_BIN" query -D -d focused)
	"$SHALEC_BIN" monitor -a daily-bugs-a daily-bugs-b || fail "create daily bug workspaces"
	"$SHALEC_BIN" desktop -f daily-bugs-a || fail "focus daily-bugs-a"
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_until "daily bug window never reached the tree" 5 windowed_count_is 1
	daily_node=$("$SHALEC_BIN" query -N -n focused)
	"$SHALEC_BIN" node -t floating || fail "float daily bug window"
	>"$SUB_OUT"
	"$SHALEC_BIN" subscribe node_transfer desktop_focus report --json >"$SUB_OUT" 2>&1 &
	SUB_PID=$!
	subscribe_ready "$SUB_PID"
	"$SHALEC_BIN" node -d daily-bugs-b || fail "transfer floating window to inactive workspace"
	"$SHALEC_BIN" query --windows -d daily-bugs-b | python3 -c '
import json, sys
windows = json.load(sys.stdin)
assert len(windows) == 1, windows
assert windows[0]["state"] == "floating", windows
assert not windows[0]["visible"], windows
' || fail "floating transfer must preserve state, membership and visibility"
	out=$("$SHALEC_BIN" wm -g)
	case "$out" in
		*Odaily-bugs-b*) ;;
		*) fail "report must count the floating destination as occupied: '$out'" ;;
	esac
	"$SHALEC_BIN" node "$daily_node" -f || fail "focus floating window by command target"
	out=$("$SHALEC_BIN" query -D -d focused)
	[ "$out" = daily-bugs-b ] || fail "floating window focus must activate its workspace, got '$out'"
	"$SHALEC_BIN" query --windows -d daily-bugs-b | python3 -c '
import json, sys
windows = json.load(sys.stdin)
assert windows[0]["visible"] and windows[0]["focused"], windows
' || fail "focused floating window must be visible and active"
	# Restore to tiled, hide the workspace, and focus its window again.
	"$SHALEC_BIN" node -t tiled || fail "restore daily bug window to tiled"
	"$SHALEC_BIN" desktop focused/daily-bugs-a -f || fail "Quickshell-style qualified desktop target"
	out=$("$SHALEC_BIN" query -D -d focused)
	[ "$out" = daily-bugs-a ] || fail "qualified desktop target ignored, got '$out'"
	"$SHALEC_BIN" node "$daily_node" -f || fail "focus tiled window on inactive workspace"
	out=$("$SHALEC_BIN" query -D -d focused)
	[ "$out" = daily-bugs-b ] || fail "tiled window focus must activate its workspace, got '$out'"
	wait_until "desktop_focus event never arrived" 5 grep -q '"event":"desktop_focus"' "$SUB_OUT"
	kill "$SUB_PID" 2>/dev/null
	wait "$SUB_PID" 2>/dev/null || true
	SUB_PID=""
	python3 - "$SUB_OUT" <<'PY'
import json, sys
rows = [json.loads(line) for line in open(sys.argv[1])]
transfers = [row for row in rows if row.get('event') == 'node_transfer']
assert len(transfers) == 1, transfers
assert transfers[0]['desktop'] != '0x0', transfers
assert transfers[0]['monitor'] != '0x0', transfers
assert transfers[0]['desktop'] != transfers[0]['dst_desktop'], transfers
assert any(row.get('event') == 'desktop_focus' for row in rows), rows
assert any(row.get('event') == 'report' for row in rows), rows
PY
	[ "$?" -eq 0 ] || fail "window focus and transfers must notify workspace subscribers"
	kill "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null || true
	CLIENT_PID=""
	b_empty() {
		[ "$("$SHALEC_BIN" query --windows -d daily-bugs-b)" = '[]' ]
	}
	wait_until "daily-bugs-b still has windows after the client exited" 5 b_empty
	"$SHALEC_BIN" desktop -f "$original_desktop" || fail "restore original workspace"
	"$SHALEC_BIN" desktop daily-bugs-a -r || fail "remove daily-bugs-a"
	"$SHALEC_BIN" desktop daily-bugs-b -r || fail "remove daily-bugs-b"
fi
