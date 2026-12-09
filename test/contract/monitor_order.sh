# shale-y9w.14 review: a parked monitor that returns at a new position takes its top-left-first
# place in query -M. The bind sets its box after the layout change, so the bind sorts it too.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	mo_base=$("$SHALEC_BIN" query -M | head -n1)
	mo_side=$("$SHALEC_BIN" query -M | tail -n1)
	mo_ids=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
ident = lambda x: "%(make)s:%(model)s:%(serial)s" % x["identity"]
m = json.load(sys.stdin)
print(ident(m[0]), ident(m[1]))
')
	mo_base_identity=${mo_ids%% *}
	mo_side_identity=${mo_ids#* }
	"$SHALEC_BIN" monitor "$mo_base" --pos 1280,0 || fail "monitor_order: move base failed"
	"$SHALEC_BIN" monitor "$mo_side" --pos 0,0 || fail "monitor_order: move side failed"
	"$SHALEC_BIN" group -r order-side "$mo_side_identity" || fail "monitor_order: group -r failed"
	"$SHALEC_BIN" group --policy order-side park || fail "monitor_order: policy failed"
	mo_order=$("$SHALEC_BIN" query -M | tr '\n' ' ')
	[ "$mo_order" = "$mo_side $mo_base " ] || fail "monitor_order: order before park is '$mo_order'"
	# shale-dsz.4: with no monitor.primary set, the default primary is the top-left monitor.
	mo_primary=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
print(" ".join(m["name"] for m in json.load(sys.stdin) if m.get("primary")))
')
	[ "$mo_primary" = "$mo_side" ] || fail "monitor_order: default primary '$mo_primary', not top-left $mo_side"

	kill -HUP "$SHALE_PID" || fail "monitor_order: SIGHUP failed"
	mo_parked() {
		"$SHALEC_BIN" query -R --json | grep -q '"name":"order-side".*"status":"parked"'
	}
	wait_until "monitor_order: side never parked" 5 mo_parked
	kill -USR2 "$SHALE_PID" || fail "monitor_order: SIGUSR2 failed"
	mo_live() {
		"$SHALEC_BIN" query -R --json | grep -q '"name":"order-side".*"status":"live"'
	}
	wait_until "monitor_order: side never came back" 5 mo_live
	mo_rects=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
print(" ".join("%s@%d" % (m["name"], m["rectangle"]["x"]) for m in json.load(sys.stdin)))
')
	mo_order=$("$SHALEC_BIN" query -M | tr '\n' ' ')
	mo_expect=$(printf '%s\n' $mo_rects | sort -t@ -k2 -n | sed 's/@.*//' | tr '\n' ' ')
	[ "$mo_order" = "$mo_expect" ] || fail "monitor_order: order after replug is '$mo_order' ($mo_rects)"
	[ "$mo_order" = "$mo_base $mo_side " ] || fail "monitor_order: side did not return right of base ($mo_rects)"

	EXPECT_FAIL_CONTAINS="no output"
	kill -HUP "$SHALE_PID" || fail "monitor_order: second SIGHUP failed"
	wait_until "monitor_order: side never parked again" 5 mo_parked
	expect_fail "group -m onto a parked monitor" "$SHALEC_BIN" group -m order-side "$mo_side_identity"
	"$SHALEC_BIN" group -m order-side "$mo_base_identity" || fail "monitor_order: reclaim failed"
fi
