# shale-y9w.10: a config reload keeps the collapse state of a role that init.lua still declares,
# so a replug after the reload returns the collapsed desktops. Roles and groups from IPC stay (shale-q0h).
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
	# rkc_side_is <status>: role side has this status. collapsed_onto_monitor_id is always "".
	rkc_side_is() {
		"$SHALEC_BIN" query -R | python3 -c '
import json, sys
r = {x["name"]: x for x in json.load(sys.stdin)}["side"]
assert r["status"] == sys.argv[1], r
assert r["collapsed_onto_monitor_id"] == "", r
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

	# rkc_roles_are <desc> <name=identity ...> / <group ...>
	rkc_roles_are() {
		rkc_got=$(python3 -c '
import json, sys
roles, groups = map(json.loads, sys.argv[1:])
print(*sorted(r["name"] + "=" + r["identity"] for r in roles), "/", *sorted(g["name"] for g in groups))
' "$("$SHALEC_BIN" query -R)" "$("$SHALEC_BIN" query -G)")
		[ "$rkc_got" = "$2" ] || fail "reload_keeps_collapse: $1: got '$rkc_got', want '$2'"
	}
	"$SHALEC_BIN" group -r ipc I:P:C || fail "reload_keeps_collapse: group -r failed"
	"$SHALEC_BIN" group -g ipcgroup ipc:1 base:1 || fail "reload_keeps_collapse: group -g failed"
	rkc_reload rkc-3
	rkc_roles_are "IPC role and group" "base=$rkc_base ipc=I:P:C side=$rkc_side / ipcgroup"
	printf 'config("easymotion.font", "rkc-4")\nrole("ipc", {identity = "L:U:A"})\ngroup("ipcgroup", {ipc = "1"})\n' >"$rkc_init"
	kill -USR1 "$SHALE_PID"
	wait_until "reload_keeps_collapse: reload rkc-4 not applied" 5 rkc_font_is rkc-4
	rkc_roles_are "the file takes both over" "ipc=L:U:A / ipcgroup"
	rkc_reload rkc-5
	rkc_roles_are "and drops them" "base=$rkc_base side=$rkc_side /"

	kill "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null
	CLIENT_PID=""
fi
