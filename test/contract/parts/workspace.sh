# workspace subject: 'workspace -a' shows a workspace on each monitor that has a subspace of it, and 'query -W'
# says which subspace is where. workspace_activate_focus.sh has the focus.
gr_workspace() { # gr_workspace <name>: "<monitor> <status>" of each subspace
	"$SHALEC_BIN" query -W --json | python3 -c '
import json, sys
[workspace] = [w for w in json.load(sys.stdin) if w["name"] == sys.argv[1]]
print(*[str(m["monitor"]) + " " + m["status"] for m in workspace["members"]], sep=", ")' "$1"
}
gr_is() { # gr_is <what> <name> <want>
	gr_out=$(gr_workspace "$2")
	[ "$gr_out" = "$3" ] || fail "workspace: $1: '$2' is '$gr_out', not '$3'"
}
gr_shown() {
	for gr_name in $("$SHALEC_BIN" query -M); do
		"$SHALEC_BIN" monitor -f "$gr_name" || fail "workspace: monitor -f $gr_name failed"
		"$SHALEC_BIN" query --subspaces -w focused
	done | tr '\n' ' '
}

add_monitor
workspaces 'workspace("first", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})
workspace("both", {"HEADLESS-1"}, {"HEADLESS-2"}) workspace("far", {"HEADLESS-9"}) workspace("free", {"any"})'
[ "$(gr_shown)" = "first side " ] || fail "workspace: at the start the monitors show '$(gr_shown)'"
"$SHALEC_BIN" workspace -a both || fail "workspace -a both failed"
[ "$(gr_shown)" = "both both " ] || fail "workspace: after workspace -a both the monitors show '$(gr_shown)'"
gr_is "two monitors" both "HEADLESS-1 live, HEADLESS-2 live"
gr_is "a monitor that never was here" far "None parked"
gr_is "never used" free "None unopened"
EXPECT_FAIL_CONTAINS="no such workspace"
expect_fail "workspace -a nosuchworkspace" "$SHALEC_BIN" workspace -a nosuchworkspace

kill -HUP "$SHALE_PID" || fail "workspace: unplug failed"
gr_parked() {
	[ "$(gr_workspace both)" = "HEADLESS-1 live, HEADLESS-2 parked" ]
}
wait_until "workspace: the subspace of the unplugged monitor does not wait" 5 gr_parked
[ "$("$SHALEC_BIN" query --subspaces | grep -c both)" = 2 ] || fail "workspace: query --subspaces has no subspace that waits"
