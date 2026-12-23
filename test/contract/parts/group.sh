# group subject: 'group -a' shows a workspace on each screen that has a section of it, and 'query -G'
# says which section is where. group_activate_focus.sh has the focus.
gr_group() { # gr_group <name>: "<monitor> <status>" of each section
	"$SHALEC_BIN" query -G --json | python3 -c '
import json, sys
[group] = [g for g in json.load(sys.stdin) if g["name"] == sys.argv[1]]
print(*[str(m["monitor"]) + " " + m["status"] for m in group["members"]], sep=", ")' "$1"
}
gr_is() { # gr_is <what> <name> <want>
	gr_out=$(gr_group "$2")
	[ "$gr_out" = "$3" ] || fail "group: $1: '$2' is '$gr_out', not '$3'"
}
gr_shown() {
	for gr_name in $("$SHALEC_BIN" query -M); do
		"$SHALEC_BIN" monitor -f "$gr_name" || fail "group: monitor -f $gr_name failed"
		"$SHALEC_BIN" query -D -d focused
	done | tr '\n' ' '
}

add_monitor
workspaces 'workspace("first", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})
workspace("both", {"HEADLESS-1"}, {"HEADLESS-2"}) workspace("far", {"HEADLESS-9"}) workspace("free", {"any"})'
[ "$(gr_shown)" = "first side " ] || fail "group: at the start the monitors show '$(gr_shown)'"
"$SHALEC_BIN" group -a both || fail "group -a both failed"
[ "$(gr_shown)" = "both both " ] || fail "group: after group -a both the monitors show '$(gr_shown)'"
gr_is "two screens" both "HEADLESS-1 live, HEADLESS-2 live"
gr_is "a screen that never was here" far "None parked"
gr_is "never used" free "None unopened"
EXPECT_FAIL_CONTAINS="no such group"
expect_fail "group -a nosuchgroup" "$SHALEC_BIN" group -a nosuchgroup

kill -HUP "$SHALE_PID" || fail "group: unplug failed"
gr_parked() {
	[ "$(gr_group both)" = "HEADLESS-1 live, HEADLESS-2 parked" ]
}
wait_until "group: the section of the unplugged screen does not wait" 5 gr_parked
[ "$("$SHALEC_BIN" query -D | grep -c both)" = 2 ] || fail "group: query -D has no section that waits"
