# shale-y9w.9: a monitor that returns with the same identity gets back exactly its desktops, in
# order, with its old visible desktop; the destination keeps exactly its own. Without a role and
# with a collapse role. The headless backend gives a replugged output the same connector, so the
# same identity; a stable identity on a new connector cannot be faked here.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	hr_base=$("$SHALEC_BIN" query -M | head -n1)
	hr_side=$("$SHALEC_BIN" query -M | tail -n1)
	"$SHALEC_BIN" monitor "$hr_base" -d b1 b2 b3 || fail "hotplug_restore: base -d failed"
	"$SHALEC_BIN" monitor "$hr_side" -d s1 s2 s3 || fail "hotplug_restore: side -d failed"
	"$SHALEC_BIN" desktop -f "$hr_side/s2" || fail "hotplug_restore: focus side/s2 failed"
	SHALE_HEADLESS_APP_ID=RestoreSide "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"

	# hr_check <label> <side visible desktop> <base visible desktop>: both rings are back.
	hr_check() {
		hr_ring=$("$SHALEC_BIN" query -D -m "$hr_base" | tr '\n' ' ')
		[ "$hr_ring" = "b1 b2 b3 " ] || fail "hotplug_restore: $1: base ring is '$hr_ring'"
		hr_ring=$("$SHALEC_BIN" query -D -m "$hr_side" | tr '\n' ' ')
		[ "$hr_ring" = "s1 s2 s3 " ] || fail "hotplug_restore: $1: side ring is '$hr_ring'"
		hr_desk=$("$SHALEC_BIN" query -D -d focused)
		[ "$hr_desk" = "$3" ] || fail "hotplug_restore: $1: base shows '$hr_desk', not $3"
		"$SHALEC_BIN" monitor -f "$hr_side" || fail "hotplug_restore: $1: focus side failed"
		hr_desk=$("$SHALEC_BIN" query -D -d focused)
		[ "$hr_desk" = "$2" ] || fail "hotplug_restore: $1: side shows '$hr_desk', not $2"
		"$SHALEC_BIN" monitor -f "$hr_base" || fail "hotplug_restore: $1: focus base failed"
	}

	"$SHALEC_BIN" desktop -f "$hr_base/b2" || fail "hotplug_restore: focus base/b2 failed"
	remove_monitor
	add_monitor
	hr_check "no role" s2 b2
	hr_side_visible() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}["RestoreSide"]
assert w["visible"], w
'
	}
	wait_until "hotplug_restore: no role: side window hidden" 3 hr_side_visible

	hr_identity=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
i = json.load(sys.stdin)[-1]["identity"]
print("%s:%s:%s" % (i["make"], i["model"], i["serial"]))
')
	"$SHALEC_BIN" group -r restore-side "$hr_identity" || fail "hotplug_restore: group -r failed"
	"$SHALEC_BIN" group --policy restore-side collapse || fail "hotplug_restore: policy failed"
	"$SHALEC_BIN" desktop -f "$hr_side/s3" || fail "hotplug_restore: focus side/s3 failed"
	"$SHALEC_BIN" desktop -f "$hr_base/b1" || fail "hotplug_restore: focus base/b1 failed"
	remove_monitor
	add_monitor
	hr_check "collapse role" s3 b1
	hr_role=$("$SHALEC_BIN" query -R | python3 -c '
import json, sys
print({x["name"]: x for x in json.load(sys.stdin)}["restore-side"]["status"])
')
	[ "$hr_role" = "live" ] || fail "hotplug_restore: collapse role is '$hr_role' after replug"

	# A profile that sets pos configures the output before its desktop list: the restore must run
	# after the list, or the list renames or drops the restored desktops (s3 is not in the list).
	mkdir -p "$XDG_CONFIG_HOME/shale"
	printf 'config("scratchpad.default", "hr-profile")\nmonitor("%s", {pos = {5000, 0}, desktop = {"s1", "s2"}})\n' \
		"$hr_identity" >"$XDG_CONFIG_HOME/shale/init.lua"
	kill -USR1 "$SHALE_PID"
	hr_reloaded() {
		[ "$("$SHALEC_BIN" config scratchpad.default)" = "hr-profile" ]
	}
	wait_until "hotplug_restore: profile reload not applied" 5 hr_reloaded
	"$SHALEC_BIN" monitor "$hr_side" -d s1 s2 s3 || fail "hotplug_restore: side -d failed"
	"$SHALEC_BIN" desktop -f "$hr_side/s2" || fail "hotplug_restore: focus side/s2 failed"
	"$SHALEC_BIN" desktop -f "$hr_base/b3" || fail "hotplug_restore: focus base/b3 failed"
	remove_monitor
	add_monitor
	hr_check "profile pos and desktops" s2 b3

	# shale-y9w.13: base shows the focused guest s2 when side returns showing s1. Base shows b2
	# again, which it showed before s2; the focus does not stay on the window that goes home hidden.
	"$SHALEC_BIN" desktop -f "$hr_side/s1" || fail "hotplug_restore: focus side/s1 failed"
	"$SHALEC_BIN" desktop -f "$hr_base/b2" || fail "hotplug_restore: focus base/b2 failed"
	remove_monitor
	"$SHALEC_BIN" desktop -f "$hr_base/s2" || fail "hotplug_restore: show s2 on base failed"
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
