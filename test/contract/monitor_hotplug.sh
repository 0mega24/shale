# monitor subject: runtime headless output hotplug. Tests monitor_connect and
# monitor_disconnect over `subscribe`.
#
# src/main.c's SIGUSR2/SIGHUP handlers are test-only (not in docs/ipc.md). They add
# or destroy a headless output, which drives the real emit sites in src/output.c.

before_count=$(printf '%s\n' "$("$SHALEC_BIN" query -M)" | grep -c .)

>"$SUB_OUT"
"$SHALEC_BIN" subscribe monitor_connect monitor_disconnect --json >"$SUB_OUT" 2>&1 &
SUB_PID=$!
subscribe_ready "$SUB_PID"

add_monitor

wait_until "subscribe --json never saw a monitor_connect event after runtime hotplug" 5 grep -q '"event":"monitor_connect"' "$SUB_OUT" ||
	cat "$SUB_OUT" >&2
case "$(cat "$SUB_OUT" 2>/dev/null)" in
	*'"event":"monitor_connect"'*'"identity":"unknown:unknown:HEADLESS-'*) ;;
	*) fail "monitor_connect event missing the expected headless identity fallback, got '$(cat "$SUB_OUT" 2>/dev/null)'" ;;
esac
mon_json_after_add=$("$SHALEC_BIN" query -M --json)
case "$mon_json_after_add" in
	*'"connector":"HEADLESS-'*'"identity":{"make":"unknown","model":"unknown","serial":"HEADLESS-'*) ;;
	*) fail "query -M --json should show the new headless monitor's identity, got '$mon_json_after_add'" ;;
esac

>"$SUB_OUT"
remove_monitor

wait_until "subscribe --json never saw a monitor_disconnect event after runtime unplug" 5 grep -q '"event":"monitor_disconnect"' "$SUB_OUT" ||
	cat "$SUB_OUT" >&2
case "$(cat "$SUB_OUT" 2>/dev/null)" in
	*'"event":"monitor_disconnect"'*'"identity":"unknown:unknown:HEADLESS-'*) ;;
	*) fail "monitor_disconnect event missing the expected headless identity fallback, got '$(cat "$SUB_OUT" 2>/dev/null)'" ;;
esac

kill "$SUB_PID" 2>/dev/null
wait "$SUB_PID" 2>/dev/null || true
SUB_PID=""

# Terse mode too, per docs/ipc.md's catalogue shape ("monitor_connect 0x02
# DEL:U2720Q:ABC123").
>"$SUB_OUT"
"$SHALEC_BIN" subscribe monitor_connect monitor_disconnect >"$SUB_OUT" 2>&1 &
SUB_PID=$!
subscribe_ready "$SUB_PID"
kill -USR2 "$SHALE_PID" || fail "SIGUSR2 (terse-mode hotplug add) failed"
wait_until "terse subscribe never saw a monitor_connect line after runtime hotplug" 5 grep -q '^monitor_connect ' "$SUB_OUT" ||
	cat "$SUB_OUT" >&2
kill -HUP "$SHALE_PID" || fail "SIGHUP (terse-mode hotplug remove) failed"
wait_until "terse subscribe never saw a monitor_disconnect line after runtime unplug" 5 grep -q '^monitor_disconnect ' "$SUB_OUT" ||
	cat "$SUB_OUT" >&2
kill "$SUB_PID" 2>/dev/null
wait "$SUB_PID" 2>/dev/null || true
SUB_PID=""

final_count=$(monitor_count)
[ "$final_count" -eq "$before_count" ] ||
	fail "monitor count should be back to baseline $before_count after add+remove twice, got $final_count"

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
