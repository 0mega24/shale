# workspace subject: 'workspace -a' shows a workspace on each monitor that has a subspace of it. workspace_activate_focus.sh has the focus.
gr_workspace() { # gr_workspace <name>: the monitor of each subspace, None for one that waits
	state '
print(*sorted(str(s.monitors[str(d["monitor"])]["name"] if d["monitor"] else None) for d in s.subspaces.values() if d["name"] == args[0]))' "$1"
}
gr_is() { # gr_is <what> <name> <want>
	gr_out=$(gr_workspace "$2")
	[ "$gr_out" = "$3" ] || fail "workspace: $1: '$2' is '$gr_out', not '$3'"
}
gr_shown() {
	state '
shown = {d["monitor"]: d["name"] for d in s.subspaces.values() if d["shown"]}
print(*[shown.get(m["id"]) for m in monitors])'
}

add_monitor
workspaces 'workspace("first", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})
workspace("both", {"HEADLESS-1"}, {"HEADLESS-2"}) workspace("far", {"HEADLESS-9"}) workspace("free", {"any"})'
[ "$(gr_shown)" = "first side" ] || fail "workspace: at the start the monitors show '$(gr_shown)'"
"$SHALEC_BIN" workspace -a both || fail "workspace -a both failed"
[ "$(gr_shown)" = "both both" ] || fail "workspace: after workspace -a both the monitors show '$(gr_shown)'"
gr_is "two monitors" both "HEADLESS-1 HEADLESS-2"
gr_is "a monitor that never was here" far None
gr_is "never used" free None
EXPECT_FAIL_CONTAINS="no such workspace"
expect_fail "workspace -a nosuchworkspace" "$SHALEC_BIN" workspace -a nosuchworkspace

kill -HUP "$SHALE_PID" || fail "workspace: unplug failed"
gr_parked() {
	[ "$(gr_workspace both)" = "HEADLESS-1 None" ]
}
wait_until "workspace: the subspace of the unplugged monitor does not wait" 5 gr_parked
