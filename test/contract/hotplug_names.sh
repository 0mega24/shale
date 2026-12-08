# shale-y9w.8: after an unplug, a guest desktop that shares its name with a desktop of the
# destination monitor is reachable by its id (`desktop -f 0x<id>`).
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	hn_base=$("$SHALEC_BIN" query -M | head -n1)
	hn_side=$("$SHALEC_BIN" query -M | tail -n1)
	"$SHALEC_BIN" monitor "$hn_base" -d 1 2 3 || fail "hotplug_names: base -d failed"
	"$SHALEC_BIN" monitor "$hn_side" -d 1 2 3 || fail "hotplug_names: side -d failed"
	"$SHALEC_BIN" desktop -f "$hn_side/2" || fail "hotplug_names: focus side/2 failed"
	SHALE_HEADLESS_APP_ID=GuestTwo "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	# The unplugged monitor's focused desktop merges into the destination; side/2 must be a guest.
	"$SHALEC_BIN" desktop -f "$hn_side/1" || fail "hotplug_names: focus side/1 failed"

	remove_monitor
	hn_guest=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print({x["app_id"]: x for x in json.load(sys.stdin)}["GuestTwo"]["desktop"]["id"])
')
	[ "$("$SHALEC_BIN" query -D -m "$hn_base" | tr '\n' ' ')" = "1 2 3 2 3 " ] ||
		fail "hotplug_names: guest desktops not on $hn_base"
	"$SHALEC_BIN" desktop -f "$hn_guest" || fail "hotplug_names: desktop -f $hn_guest failed"
	hn_guest_focused() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}["GuestTwo"]
assert w["visible"] and w["focused"], w
'
	}
	wait_until "hotplug_names: guest window not focused" 3 hn_guest_focused
	expect_fail "hotplug_names: unknown id" "$SHALEC_BIN" desktop -f 0xffffff

	kill "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null
	CLIENT_PID=""
fi
