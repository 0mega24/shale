# shale-y9w.11: role a collapses onto b, then b collapses onto the base monitor. Each monitor that
# returns gets back its own desktops, and b also those of a: it is the fallback. The headless backend unplugs the newest output and
# replugs the lowest free connector, so b returns before a.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	add_monitor
	hc_ids=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
for m in json.load(sys.stdin):
    i = m["identity"]
    print(m["name"], "%s:%s:%s" % (i["make"], i["model"], i["serial"]))
')
	hc_base=$(echo "$hc_ids" | sed -n 1p | cut -d' ' -f1)
	hc_b=$(echo "$hc_ids" | sed -n 2p | cut -d' ' -f1)
	hc_a=$(echo "$hc_ids" | sed -n 3p | cut -d' ' -f1)
	mkdir -p "$XDG_CONFIG_HOME/shale"
	printf 'role("b", {identity = "%s", policy = "collapse"})\nrole("a", {identity = "%s", policy = "collapse", fallback = "b"})\n' \
		"$(echo "$hc_ids" | sed -n 2p | cut -d' ' -f2)" \
		"$(echo "$hc_ids" | sed -n 3p | cut -d' ' -f2)" >"$XDG_CONFIG_HOME/shale/init.lua"
	kill -USR1 "$SHALE_PID"
	hc_roles_live() {
		"$SHALEC_BIN" query -R | python3 -c '
import json, sys
r = {x["name"]: x["status"] for x in json.load(sys.stdin)}
assert r.get("a") == "live" and r.get("b") == "live", r
'
	}
	wait_until "hotplug_chain: roles not live" 5 hc_roles_live

	"$SHALEC_BIN" monitor "$hc_base" -d x1 || fail "hotplug_chain: base -d failed"
	"$SHALEC_BIN" monitor "$hc_b" -d b1 b2 || fail "hotplug_chain: b -d failed"
	"$SHALEC_BIN" monitor "$hc_a" -d a1 a2 || fail "hotplug_chain: a -d failed"
	"$SHALEC_BIN" desktop -f "$hc_a/a2" || fail "hotplug_chain: focus a/a2 failed"
	"$SHALEC_BIN" desktop -f "$hc_base/x1" || fail "hotplug_chain: focus base/x1 failed"

	# hc_ring_is <monitor> <ring>
	hc_ring_is() {
		hc_ring=$("$SHALEC_BIN" query -D -m "$1" | tr '\n' ' ')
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
	hc_desk=$("$SHALEC_BIN" query -D -d focused)
	[ "$hc_desk" = "a2" ] || fail "hotplug_chain: a shows '$hc_desk', not a2"
fi
