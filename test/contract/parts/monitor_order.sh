# shale-y9w.14 review: a parked monitor that returns at a new position takes its top-left-first
# place in query -M. The bind sets its box after the layout change, so the bind sorts it too.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	mo_base=$("$SHALEC_BIN" query -M | head -n1)
	mo_side=$("$SHALEC_BIN" query -M | tail -n1)
	workspaces 'workspace("base", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})'
	"$SHALEC_BIN" monitor "$mo_base" --pos 1280,0 || fail "monitor_order: move base failed"
	"$SHALEC_BIN" monitor "$mo_side" --pos 0,0 || fail "monitor_order: move side failed"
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
		"$SHALEC_BIN" query -G | grep -q '"name":"side".*"status":"parked"'
	}
	wait_until "monitor_order: side never parked" 5 mo_parked
	kill -USR2 "$SHALE_PID" || fail "monitor_order: SIGUSR2 failed"
	mo_live() {
		"$SHALEC_BIN" query -G | grep -q '"name":"side".*"status":"live"'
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
fi
