# shale-y9w.1.1: the subspaces that "any" monitor can have go to the primary monitor after an unplug.
# Its subspaces become hidden guests; the destination keeps its own visible subspace.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	hm_base=$("$SHALEC_BIN" query -M | head -n1)
	hm_side=$("$SHALEC_BIN" query -M | tail -n1)
	workspaces 'for n in ("123"):gmatch(".") do workspace(n, {"HEADLESS-1"}, {"HEADLESS-2", "any"}) end'
	"$SHALEC_BIN" subspace -f "$hm_side/1" || fail "hotplug_merge: focus side/1 failed"
	SHALE_HEADLESS_APP_ID=GuestOne "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	"$SHALEC_BIN" subspace -f "$hm_base/2" || fail "hotplug_merge: focus base/2 failed"

	remove_monitor
	[ "$("$SHALEC_BIN" query --subspaces -m "$hm_base" | tr '\n' ' ')" = "1 2 3 1 2 3 " ] ||
		fail "hotplug_merge: ring is '$("$SHALEC_BIN" query --subspaces -m "$hm_base" | tr '\n' ' ')'"
	[ "$("$SHALEC_BIN" query --subspaces -w focused)" = "2" ] ||
		fail "hotplug_merge: $hm_base lost its visible subspace"
	hm_guest_hidden() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}["GuestOne"]
assert not w["visible"], w
'
	}
	wait_until "hotplug_merge: guest window still visible" 3 hm_guest_hidden
	hm_guest=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print({x["app_id"]: x for x in json.load(sys.stdin)}["GuestOne"]["subspace"]["id"])
')
	"$SHALEC_BIN" subspace -f "$hm_guest" || fail "hotplug_merge: subspace -f $hm_guest failed"
	hm_guest_focused() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}["GuestOne"]
assert w["visible"] and w["focused"], w
'
	}
	wait_until "hotplug_merge: guest window not focused" 3 hm_guest_focused
	kill "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null
	CLIENT_PID=""

	# shale-dsz.5: the headless backend unplugs the newest monitor. With focus on the middle one,
	# the guests go to the primary (the first monitor) and not to the focused one.
	add_monitor
	add_monitor
	hm_mid=$("$SHALEC_BIN" query -M | sed -n 2p)
	hm_last=$("$SHALEC_BIN" query -M | sed -n 3p)
	workspaces 'workspace("1", {"HEADLESS-1"}) workspace("2", {"HEADLESS-2", "any"})
workspace("7", {"HEADLESS-3", "any"}) workspace("8", {"HEADLESS-3", "any"})'
	"$SHALEC_BIN" monitor -f "$hm_mid" || fail "hotplug_merge: focus $hm_mid failed"
	remove_monitor
	hm_base_ring=$("$SHALEC_BIN" query --subspaces -m "$hm_base" | tr '\n' ' ')
	case "$hm_base_ring" in
		*" 7 8 ") ;;
		*) fail "hotplug_merge: guests not on primary $hm_base: '$hm_base_ring'" ;;
	esac

	# When the primary leaves, its guests go to the first monitor that is connected.
	add_monitor
	hm_last=$("$SHALEC_BIN" query -M | sed -n 3p)
	"$SHALEC_BIN" monitor "$hm_last" --primary || fail "hotplug_merge: $hm_last --primary failed"
	"$SHALEC_BIN" monitor -f "$hm_mid" || fail "hotplug_merge: focus $hm_mid failed"
	remove_monitor
	hm_base_ring=$("$SHALEC_BIN" query --subspaces -m "$hm_base" | tr '\n' ' ')
	case "$hm_base_ring" in
		*" 7 8 ") ;;
		*) fail "hotplug_merge: primary's guests not on $hm_base: '$hm_base_ring'" ;;
	esac
	"$SHALEC_BIN" monitor "$hm_base" --primary || fail "hotplug_merge: $hm_base --primary failed"
	remove_monitor
fi
