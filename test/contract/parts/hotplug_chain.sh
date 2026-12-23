# shale-y9w.11: the subspaces of monitor a go to b, then with those of b to the base. Each monitor that
# returns gets back its own ones, and b also those of a: it is the next choice of their lines. The
# headless backend unplugs the newest output and replugs the lowest free connector, so b returns first.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	add_monitor
	hc_base=HEADLESS-1
	hc_b=HEADLESS-2
	hc_a=HEADLESS-3
	workspaces 'workspace("x1", {"HEADLESS-1"})
for _, n in ipairs{"b1", "b2"} do workspace(n, {"HEADLESS-2", "HEADLESS-1"}) end
for _, n in ipairs{"a1", "a2"} do workspace(n, {"HEADLESS-3", "HEADLESS-2", "HEADLESS-1"}) end'
	"$SHALEC_BIN" subspace -f "$hc_a/a2" || fail "hotplug_chain: focus a/a2 failed"
	"$SHALEC_BIN" subspace -f "$hc_base/x1" || fail "hotplug_chain: focus base/x1 failed"

	# hc_ring_is <monitor> <ring>
	hc_ring_is() {
		hc_ring=$("$SHALEC_BIN" query --subspaces -m "$1" | tr '\n' ' ')
		[ "$hc_ring" = "$2" ] || fail "hotplug_chain: $1 ring is '$hc_ring', not '$2'"
	}
	remove_monitor
	hc_ring_is "$hc_b" "b1 b2 a1 a2 "
	remove_monitor
	hc_ring_is "$hc_base" "x1 b1 b2 a1 a2 "
	add_monitor
	hc_ring_is "$hc_b" "b1 b2 a1 a2 "
	hc_ring_is "$hc_base" "x1 "
	add_monitor
	hc_ring_is "$hc_a" "a1 a2 "
	hc_ring_is "$hc_b" "b1 b2 "
	hc_ring_is "$hc_base" "x1 "
	"$SHALEC_BIN" monitor -f "$hc_a" || fail "hotplug_chain: focus a failed"
	hc_desk=$("$SHALEC_BIN" query --subspaces -w focused)
	[ "$hc_desk" = "a2" ] || fail "hotplug_chain: a shows '$hc_desk', not a2"
fi
