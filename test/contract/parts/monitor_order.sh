# shale-y9w.14: a monitor that moves takes its top-left-first place in the order of monitors, and so does a parked
# one that returns at a new position. The bind sets its box after the layout change, so the bind sorts it too.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	mo_names() { # as shale counts them
		for mo_n in 1 2; do
			"$SHALEC_BIN" subspace -f "^$mo_n/^1" && focused monitor
		done | paste -sd ' '
	}
	add_monitor
	mo_base=HEADLESS-1 mo_side=HEADLESS-2
	workspaces 'workspace("base", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})'
	"$SHALEC_BIN" monitor "$mo_base" --pos 1280,0 || fail "monitor_order: move base failed"
	"$SHALEC_BIN" monitor "$mo_side" --pos 0,0 || fail "monitor_order: move side failed"
	mo_order=$(mo_names)
	[ "$mo_order" = "$mo_side $mo_base" ] || fail "monitor_order: order before park is '$mo_order'"
	remove_monitor
	add_monitor
	mo_order=$(mo_names)
	[ "$mo_order" = "$mo_base $mo_side" ] || fail "monitor_order: side did not return right of base, but '$mo_order'"
	state 'assert [m["name"] for m in monitors] == args, monitors' "$mo_base" "$mo_side" || fail "monitor_order: the boxes have another order"
fi
