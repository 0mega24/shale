# shale-y9w.13: 'group -m' takes a collapsed role's desktops from the monitor that shows one of
# them. That monitor shows its next desktop with its windows; the moved window hides on the
# target, and no focused window is hidden.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	add_monitor # the side monitor: SIGHUP removes the newest output first
	rp_monitors=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
m = json.load(sys.stdin)
ident = lambda x: "%(make)s:%(model)s:%(serial)s" % x["identity"]
print(m[0]["name"], m[1]["name"], ident(m[1]), m[2]["name"], ident(m[2]))
')
	set -- $rp_monitors
	rp_base=$1
	rp_target=$2
	rp_target_identity=$3
	rp_side=$4
	rp_side_identity=$5
	"$SHALEC_BIN" group -r reclaim-side "$rp_side_identity" || fail "group_reclaim_parked: group -r failed"
	"$SHALEC_BIN" group --policy reclaim-side collapse || fail "group_reclaim_parked: policy failed"
	"$SHALEC_BIN" monitor "$rp_side" -d rs1 || fail "group_reclaim_parked: side -d failed"
	"$SHALEC_BIN" monitor -f "$rp_base" || fail "group_reclaim_parked: focus base failed"
	SHALE_HEADLESS_APP_ID=ReclaimA "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	"$SHALEC_BIN" monitor -f "$rp_side" || fail "group_reclaim_parked: focus side failed"
	SHALE_HEADLESS_APP_ID=ReclaimB "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"

	remove_monitor
	"$SHALEC_BIN" desktop -f "$rp_base/rs1" || fail "group_reclaim_parked: show rs1 on base failed"
	rp_windows() {
		"$SHALEC_BIN" query --windows | RP_EXPECT="$1" RP_TARGET="$rp_target" python3 -c '
import json, os, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}
a, b = w["ReclaimA"], w["ReclaimB"]
if os.environ["RP_EXPECT"] == "guest":
    assert b["visible"] and b["focused"] and not a["visible"], (a, b)
else:
    assert a["visible"], a
    assert not b["visible"] and b["monitor"]["name"] == os.environ["RP_TARGET"], b
    for x in w.values():
        assert x["visible"] or not x["focused"], x
'
	}
	wait_until "group_reclaim_parked: base does not show rs1" 3 rp_windows guest
	"$SHALEC_BIN" group -m reclaim-side "$rp_target_identity" || fail "group_reclaim_parked: group -m failed"
	wait_until "group_reclaim_parked: windows after reclaim" 3 rp_windows reclaimed
	wait_until "group_reclaim_parked: focus after reclaim" 3 focus_valid

	kill "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
fi
