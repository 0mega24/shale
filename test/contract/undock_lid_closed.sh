# shale-ib0: lid closed, then the dock is unplugged. With automatic positions the dock is where the
# parked laptop was, so a laptop window that was shown entered the output that was going away, and
# wlroots aborted.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	mkdir -p "$XDG_CONFIG_HOME/shale"
	cat >"$XDG_CONFIG_HOME/shale/init.lua" <<'EOF'
profile("default", {show = {duration_ms = 0}, hide = {duration_ms = 0}, open = {duration_ms = 0}, geometry = {duration_ms = 0}})
monitor("unknown:unknown:HEADLESS-1", {desktop = {"1"}})
monitor("unknown:unknown:HEADLESS-2", {desktop = {"1"}})
role("laptop", {identity = "unknown:unknown:HEADLESS-1", policy = "park"})
role("primary", {identity = "unknown:unknown:HEADLESS-2", policy = "collapse", fallback = "laptop"})
group("g1", {laptop = "1", primary = "1"})
EOF
	kill -USR1 "$SHALE_PID"
	ul_grouped() {
		"$SHALEC_BIN" query -G | grep -q g1
	}
	wait_until "undock_lid_closed: roles not applied" 5 ul_grouped
	ul_enabled_is() {
		"$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
print(sum(m["enabled"] for m in json.load(sys.stdin)))
' | grep -qx "$1"
	}
	# Both windows are there.
	ul_windows() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
assert sorted(w["app_id"] for w in json.load(sys.stdin)) == ["Dock", "Laptop"]
'
	}
	"$SHALEC_BIN" monitor -f "$("$SHALEC_BIN" query -M | head -n1)" || fail "undock_lid_closed: focus laptop failed"
	SHALE_HEADLESS_APP_ID=Laptop "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	"$SHALEC_BIN" monitor -f HEADLESS-2 || fail "undock_lid_closed: focus dock failed"
	SHALE_HEADLESS_APP_ID=Dock "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"

	"$SHALEC_BIN" monitor HEADLESS-1 --enabled false || fail "undock_lid_closed: lid close failed"
	wait_until "undock_lid_closed: lid closed" 5 ul_enabled_is 1
	kill -HUP "$SHALE_PID" || fail "undock_lid_closed: unplug failed"
	wait_until "undock_lid_closed: dock unplugged" 2 ul_enabled_is 0
	kill -USR2 "$SHALE_PID" || fail "undock_lid_closed: dock failed"
	wait_until "undock_lid_closed: docked again" 2 ul_enabled_is 1
	ul_windows || fail "undock_lid_closed: a window is lost"

	kill "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
fi
