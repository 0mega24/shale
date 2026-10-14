# monitor subject: runtime headless output hotplug
# (.wiki/archive/docs/execution-plan-2026-07-27.md Step 5). Contract-tests
# monitor_connect/monitor_disconnect over `subscribe` for the first time --
# previously build-verified/manually verified only (see .wiki/archive/docs/phase-audit.md
# Phase 3), since there was no way to add or remove a headless output after
# boot. src/main.c's SIGUSR2/SIGHUP handlers are test-only scaffolding (not
# in .wiki/reference/ipc.md, no man page): they find the headless backend at runtime
# via wlr_multi_for_each_backend and add/destroy a wlr_headless output,
# which drives the real server_new_output()/output_destroy() emit sites in
# src/output.c exactly like a real hotplug would.

before_count=$(printf '%s\n' "$("$SHALEC_BIN" query -M)" | grep -c .)

>"$SUB_OUT"
"$SHALEC_BIN" subscribe monitor_connect monitor_disconnect --json >"$SUB_OUT" 2>&1 &
SUB_PID=$!
sleep 0.3

kill -USR2 "$SHALE_PID" || fail "SIGUSR2 (runtime headless output add) failed"
i=0
while true; do
	after_add_count=$(printf '%s\n' "$("$SHALEC_BIN" query -M)" | grep -c .)
	[ "$after_add_count" -gt "$before_count" ] && break
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "monitor count never increased after SIGUSR2 (still $after_add_count)"
		break
	fi
	sleep 0.1
done
[ "$after_add_count" -eq "$((before_count + 1))" ] ||
	fail "expected $((before_count + 1)) monitors after SIGUSR2, got $after_add_count"

i=0
while ! grep -q '"event":"monitor_connect"' "$SUB_OUT" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "subscribe --json never saw a monitor_connect event after runtime hotplug"
		cat "$SUB_OUT" >&2
		break
	fi
	sleep 0.1
done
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
kill -HUP "$SHALE_PID" || fail "SIGHUP (runtime headless output remove) failed"
i=0
while true; do
	after_remove_count=$(printf '%s\n' "$("$SHALEC_BIN" query -M)" | grep -c .)
	[ "$after_remove_count" -eq "$before_count" ] && break
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "monitor count never dropped back to $before_count after SIGHUP (still $after_remove_count)"
		break
	fi
	sleep 0.1
done

i=0
while ! grep -q '"event":"monitor_disconnect"' "$SUB_OUT" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "subscribe --json never saw a monitor_disconnect event after runtime unplug"
		cat "$SUB_OUT" >&2
		break
	fi
	sleep 0.1
done
case "$(cat "$SUB_OUT" 2>/dev/null)" in
	*'"event":"monitor_disconnect"'*'"identity":"unknown:unknown:HEADLESS-'*) ;;
	*) fail "monitor_disconnect event missing the expected headless identity fallback, got '$(cat "$SUB_OUT" 2>/dev/null)'" ;;
esac

kill "$SUB_PID" 2>/dev/null
wait "$SUB_PID" 2>/dev/null || true
SUB_PID=""

# Terse mode too, per .wiki/reference/ipc.md's catalogue shape ("monitor_connect 0x02
# DEL:U2720Q:ABC123").
>"$SUB_OUT"
"$SHALEC_BIN" subscribe monitor_connect monitor_disconnect >"$SUB_OUT" 2>&1 &
SUB_PID=$!
sleep 0.3
kill -USR2 "$SHALE_PID" || fail "SIGUSR2 (terse-mode hotplug add) failed"
i=0
while ! grep -q '^monitor_connect ' "$SUB_OUT" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "terse subscribe never saw a monitor_connect line after runtime hotplug"
		cat "$SUB_OUT" >&2
		break
	fi
	sleep 0.1
done
kill -HUP "$SHALE_PID" || fail "SIGHUP (terse-mode hotplug remove) failed"
i=0
while ! grep -q '^monitor_disconnect ' "$SUB_OUT" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "terse subscribe never saw a monitor_disconnect line after runtime unplug"
		cat "$SUB_OUT" >&2
		break
	fi
	sleep 0.1
done
kill "$SUB_PID" 2>/dev/null
wait "$SUB_PID" 2>/dev/null || true
SUB_PID=""

final_count=$(printf '%s\n' "$("$SHALEC_BIN" query -M)" | grep -c .)
[ "$final_count" -eq "$before_count" ] ||
	fail "monitor count should be back to baseline $before_count after add+remove twice, got $final_count"
