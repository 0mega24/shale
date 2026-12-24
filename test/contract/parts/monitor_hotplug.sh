# monitor subject: runtime headless output hotplug. contract/stream.py has what the stream says then.
#
# src/main.c's SIGUSR2/SIGHUP handlers are test-only (not in docs/ipc.md). They add
# or destroy a headless output.

before_count=$(monitor_count)
add_monitor
state 'assert any(m["identity"].startswith("unknown:unknown:HEADLESS-") for m in monitors[1:]), monitors' ||
	fail "the new headless monitor has no identity"
remove_monitor
monitor_count_is "$before_count" || fail "monitor count should be back to baseline $before_count after add+remove, got $(monitor_count)"

# A monitor that leaves and comes back keeps its identity, so the reconnect paths are reachable.
identities() {
	state 'print(*sorted(m["identity"] for m in monitors))'
}
add_monitor
with_extra=$(identities)
remove_monitor
add_monitor
[ "$(identities)" = "$with_extra" ] ||
	fail "a re-added headless monitor changed identity: '$with_extra' -> '$(identities)'"
remove_monitor
