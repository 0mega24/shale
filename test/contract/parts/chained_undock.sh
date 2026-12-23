# shale-115: secondary collapses onto primary, then primary onto the closed laptop. A window of
# secondary keeps its own home through both, tiled and floating.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	add_monitor
	# cu_lines <the list for the third monitor>
	cu_lines() {
		workspaces 'for i = 1, 3 do monitor("unknown:unknown:HEADLESS-" .. i, {pos = {(i - 1) * 1280, 0}}) end
for _, n in ipairs{"3", "4"} do workspace(n, {"HEADLESS-1"}, {"HEADLESS-2", "HEADLESS-1"}'"$1"') end'
	}
	cu_lines ', {"HEADLESS-3", "HEADLESS-2", "HEADLESS-1"}'
	"$SHALEC_BIN" subspace -f HEADLESS-3/4 || fail "chained_undock: focus secondary/4 failed"
	SHALE_HEADLESS_APP_ID=Tiled "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	"$SHALEC_BIN" subspace -f HEADLESS-3/3 || fail "chained_undock: focus secondary/3 failed"
	SHALE_HEADLESS_APP_ID=Floating "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"
	"$SHALEC_BIN" node -t floating || fail "chained_undock: float failed"

	cu_enabled_is() {
		"$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
print(sum(m["enabled"] for m in json.load(sys.stdin)))
' | grep -qx "$1"
	}
	# cu_signal <HUP|USR2> <n>: unplugs the newest output or plugs one in; then n are on.
	cu_signal() {
		kill "-$1" "$SHALE_PID" || fail "chained_undock: SIG$1 failed"
		wait_until "chained_undock: $2 outputs on after SIG$1" 5 cu_enabled_is "$2"
	}
	# cu_at <Floating at> <Tiled at>: output/subspace of both windows.
	cu_at() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
got = {w["app_id"]: w["monitor"]["name"] + "/" + w["subspace"]["name"] for w in json.load(sys.stdin)}
assert got == dict(zip(("Floating", "Tiled"), sys.argv[1:])), got
' "$@"
	}
	"$SHALEC_BIN" monitor HEADLESS-1 --enabled false || fail "chained_undock: lid close failed"
	cu_signal HUP 1
	cu_signal HUP 0
	"$SHALEC_BIN" monitor HEADLESS-1 --enabled true || fail "chained_undock: lid open failed"
	cu_signal USR2 2
	cu_signal USR2 3
	wait_until "chained_undock: windows not home after both were off" 3 cu_at HEADLESS-3/3 HEADLESS-3/4

	# A drag to another output is a move by the user, so the window stays there.
	cu_floating=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print({w["app_id"]: w["id"] for w in json.load(sys.stdin)}["Floating"])')
	"$SHALEC_BIN" subspace -f HEADLESS-1/3 || fail "chained_undock: focus laptop/3 failed"
	cu_signal HUP 2
	"$SHALEC_BIN" node "$cu_floating" -v -1280 0 || fail "chained_undock: drag failed"
	cu_signal USR2 3
	wait_until "chained_undock: a dragged window left" 3 cu_at HEADLESS-1/3 HEADLESS-3/4
	"$SHALEC_BIN" node "$cu_floating" -w HEADLESS-3/3 || fail "chained_undock: move failed"

	# A reload without the subspace: its windows go to another one of the workspace, for good.
	cu_signal HUP 2
	cu_lines ""
	cu_signal HUP 1
	cu_signal USR2 2
	wait_until "chained_undock: windows of a dropped subspace" 3 cu_at HEADLESS-1/3 HEADLESS-1/4

	kill "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
fi
