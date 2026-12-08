# shale-y9w.10: a config reload keeps the collapse state of a role that init.lua still declares,
# so a replug after the reload returns the collapsed desktops.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	rkc_ids=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
for m in json.load(sys.stdin):
    i = m["identity"]
    print("%s:%s:%s" % (i["make"], i["model"], i["serial"]))
')
	rkc_base=$(echo "$rkc_ids" | head -n1)
	rkc_side=$(echo "$rkc_ids" | tail -n1)
	rkc_init="$XDG_CONFIG_HOME/shale/init.lua"
	mkdir -p "$XDG_CONFIG_HOME/shale"

	# rkc_reload <mark>: reloads init.lua and waits until its easymotion.font mark is applied.
	rkc_reload() {
		printf 'config("easymotion.font", "%s")\nrole("base", {identity = "%s"})\nrole("side", {identity = "%s", policy = "collapse", fallback = "base"})\n' \
			"$1" "$rkc_base" "$rkc_side" >"$rkc_init"
		kill -USR1 "$SHALE_PID"
		wait_until "reload_keeps_collapse: reload $1 not applied" 5 rkc_font_is "$1"
	}
	rkc_font_is() {
		[ "$("$SHALEC_BIN" config easymotion.font)" = "$1" ]
	}
	# rkc_side_is <status>: role side has this status, and a collapsed one names its destination.
	rkc_side_is() {
		"$SHALEC_BIN" query -R | python3 -c '
import json, sys
r = {x["name"]: x for x in json.load(sys.stdin)}["side"]
assert r["status"] == sys.argv[1], r
assert sys.argv[1] != "collapsed" or r["collapsed_onto_monitor_id"] not in ("", "0x0"), r
' "$1"
	}
	rkc_visible() {
		"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}
assert w["ReloadSide"]["visible"], w["ReloadSide"]
'
	}

	rkc_reload rkc-1
	wait_until "reload_keeps_collapse: side not live" 3 rkc_side_is live
	"$SHALEC_BIN" monitor -f "$("$SHALEC_BIN" query -M | tail -n1)" ||
		fail "reload_keeps_collapse: focus side failed"
	SHALE_HEADLESS_APP_ID=ReloadSide "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"

	remove_monitor
	wait_until "reload_keeps_collapse: side not collapsed" 3 rkc_side_is collapsed
	rkc_reload rkc-2
	rkc_side_is collapsed || fail "reload_keeps_collapse: reload dropped the collapse"
	add_monitor
	wait_until "reload_keeps_collapse: replug did not restore" 3 rkc_visible

	kill "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null
	CLIENT_PID=""
fi
