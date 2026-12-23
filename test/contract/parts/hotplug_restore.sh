# shale-y9w.9: a monitor that returns with the same identity gets back exactly its subspaces, in
# order, with its old visible subspace; the destination keeps exactly its own. The headless backend gives a replugged output the same connector, so the
# same identity; a stable identity on a new connector cannot be faked here.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	hr_base=$("$SHALEC_BIN" query -M | head -n1)
	hr_side=$("$SHALEC_BIN" query -M | tail -n1)
	hr_lines='for i = 1, 3 do workspace("b" .. i, {"HEADLESS-1"}) workspace("s" .. i, {"HEADLESS-2", "any"}) end'
	workspaces "$hr_lines"
	"$SHALEC_BIN" subspace -f "$hr_side/s2" || fail "hotplug_restore: focus side/s2 failed"
	SHALE_HEADLESS_APP_ID=RestoreSide "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"

	# hr_check <label> <side visible subspace> <base visible subspace>: both rings are back.
	hr_check() {
		hr_ring=$("$SHALEC_BIN" query --subspaces -m "$hr_base" | tr '\n' ' ')
		[ "$hr_ring" = "b1 b2 b3 " ] || fail "hotplug_restore: $1: base ring is '$hr_ring'"
		hr_ring=$("$SHALEC_BIN" query --subspaces -m "$hr_side" | tr '\n' ' ')
		[ "$hr_ring" = "s1 s2 s3 " ] || fail "hotplug_restore: $1: side ring is '$hr_ring'"
		hr_desk=$("$SHALEC_BIN" query --subspaces -w focused)
		[ "$hr_desk" = "$3" ] || fail "hotplug_restore: $1: base shows '$hr_desk', not $3"
		"$SHALEC_BIN" monitor -f "$hr_side" || fail "hotplug_restore: $1: focus side failed"
		hr_desk=$("$SHALEC_BIN" query --subspaces -w focused)
		[ "$hr_desk" = "$2" ] || fail "hotplug_restore: $1: side shows '$hr_desk', not $2"
		"$SHALEC_BIN" monitor -f "$hr_base" || fail "hotplug_restore: $1: focus base failed"
	}

	"$SHALEC_BIN" subspace -f "$hr_base/b2" || fail "hotplug_restore: focus base/b2 failed"
	remove_monitor
	add_monitor
	hr_check "replug" s2 b2
	hr_side_visible() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}["RestoreSide"]
assert w["visible"], w
'
	}
	wait_until "hotplug_restore: side window hidden" 3 hr_side_visible

	# A profile that sets pos configures the output when it is plugged in.
	workspaces "$hr_lines"' monitor("unknown:unknown:HEADLESS-2", {pos = {5000, 0}})'
	"$SHALEC_BIN" subspace -f "$hr_side/s2" || fail "hotplug_restore: focus side/s2 failed"
	"$SHALEC_BIN" subspace -f "$hr_base/b3" || fail "hotplug_restore: focus base/b3 failed"
	remove_monitor
	add_monitor
	hr_check "profile pos" s2 b3

	# shale-y9w.13: base shows the focused guest s2 when side returns showing s1. Base shows b2
	# again, which it showed before s2; the focus does not stay on the window that goes home hidden.
	"$SHALEC_BIN" subspace -f "$hr_side/s1" || fail "hotplug_restore: focus side/s1 failed"
	"$SHALEC_BIN" subspace -f "$hr_base/b2" || fail "hotplug_restore: focus base/b2 failed"
	remove_monitor
	"$SHALEC_BIN" subspace -f "$hr_base/s2" || fail "hotplug_restore: show s2 on base failed"
	add_monitor
	hr_check "focused guest" s1 b2
	hr_focus_ok() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
for x in json.load(sys.stdin):
    assert x["visible"] or not x["focused"], x
    assert x["app_id"] != "RestoreSide" or not x["visible"], x
'
	}
	wait_until "hotplug_restore: focused guest: focus on a hidden window" 3 hr_focus_ok

	kill "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null
	CLIENT_PID=""
fi
