# monitor subject: runtime headless output hotplug. contract/stream.py has what the stream says then.
#
# src/main.c's SIGUSR2/SIGHUP handlers are test-only (not in docs/ipc.md). They add
# or destroy a headless output.

before_count=$(printf '%s\n' "$("$SHALEC_BIN" query -M)" | grep -c .)

add_monitor

mon_json_after_add=$("$SHALEC_BIN" query -M --json)
case "$mon_json_after_add" in
	*'"connector":"HEADLESS-'*'"identity":{"make":"unknown","model":"unknown","serial":"HEADLESS-'*) ;;
	*) fail "query -M --json should show the new headless monitor's identity, got '$mon_json_after_add'" ;;
esac

remove_monitor

final_count=$(monitor_count)
[ "$final_count" -eq "$before_count" ] ||
	fail "monitor count should be back to baseline $before_count after add+remove, got $final_count"

# A monitor that leaves and comes back keeps its identity, so the reconnect paths are reachable.
identities() {
	"$SHALEC_BIN" query -M --json | python3 -c 'import json, sys
print(" ".join(sorted("%(make)s:%(model)s:%(serial)s" % m["identity"] for m in json.load(sys.stdin))))'
}
add_monitor
with_extra=$(identities)
remove_monitor
add_monitor
[ "$(identities)" = "$with_extra" ] ||
	fail "a re-added headless monitor changed identity: '$with_extra' -> '$(identities)'"
remove_monitor

# shale-y9w.14: a monitor that moves takes its top-left-first place in query -M.
add_monitor
mh_first=$("$SHALEC_BIN" query -M | head -n1)
mh_second=$("$SHALEC_BIN" query -M | tail -n1)
"$SHALEC_BIN" monitor "$mh_first" --pos 1280,0 || fail "monitor_hotplug: move $mh_first failed"
"$SHALEC_BIN" monitor "$mh_second" --pos 0,0 || fail "monitor_hotplug: move $mh_second failed"
mh_order=$("$SHALEC_BIN" query -M | tr '\n' ' ')
[ "$mh_order" = "$mh_second $mh_first " ] || fail "monitor_hotplug: order after move is '$mh_order'"
"$SHALEC_BIN" monitor "$mh_second" --pos 1280,0 || fail "monitor_hotplug: move $mh_second back failed"
"$SHALEC_BIN" monitor "$mh_first" --pos 0,0 || fail "monitor_hotplug: move $mh_first back failed"
mh_order=$("$SHALEC_BIN" query -M | tr '\n' ' ')
[ "$mh_order" = "$mh_first $mh_second " ] || fail "monitor_hotplug: order after move back is '$mh_order'"
remove_monitor
