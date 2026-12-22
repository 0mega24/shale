#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

shale_env

CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"
CLIENT_LOG2="$XDG_RUNTIME_DIR/client2.log"
CLIENT_PID=""
CLIENT_PID2=""

cleanup() {
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$CLIENT_PID2" ] && kill "$CLIENT_PID2" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

# shale-dsz.3: startup focus goes to the primary monitor, not the first output that binds.
mkdir -p "$XDG_CONFIG_HOME/shale"
printf 'config({["monitor.primary"] = "HEADLESS-3"})\n' >"$XDG_CONFIG_HOME/shale/init.lua"
shale_start SHALE_HEADLESS_EXTRA_OUTPUTS=2 "$SHALE_BIN"

out=$("$SHALEC_BIN" query -M)
mon_count=$(printf '%s\n' "$out" | grep -c .)
[ "$mon_count" -eq 3 ] || fail "expected 3 headless monitors, got $mon_count: $out"
third=$(printf '%s\n' "$out" | sed -n 3p)
focused=$("$SHALEC_BIN" query -M -m focused)
[ "$focused" = "$third" ] || fail "startup focus expected primary $third, got '$focused'"
"$SHALEC_BIN" monitor -f "$(printf '%s\n' "$out" | sed -n 1p)" || fail "monitor -f first failed"

"$SHALEC_BIN" desktop -n alpha || fail "desktop -n alpha on first monitor failed"
"$SHALEC_BIN" monitor -f next || fail "monitor -f next to second monitor failed"
"$SHALEC_BIN" desktop -n beta || fail "desktop -n beta on second monitor failed"
"$SHALEC_BIN" monitor -f next || fail "monitor -f next to third monitor failed"
"$SHALEC_BIN" desktop -n gamma || fail "desktop -n gamma on third monitor failed"
"$SHALEC_BIN" monitor -a gamma-extra || fail "monitor -a gamma-extra on third monitor failed"

out=$("$SHALEC_BIN" query -m focused -D)
[ "$out" = "gamma
gamma-extra" ] || fail "third monitor desktop ring expected gamma/gamma-extra, got '$out'"
out=$("$SHALEC_BIN" query -m prev -D)
[ "$out" = "beta" ] || fail "second monitor desktop ring expected beta, got '$out'"
out=$("$SHALEC_BIN" query -m next -D)
[ "$out" = "alpha" ] || fail "wrapped first monitor desktop ring expected alpha, got '$out'"

# shale-y9w.3.2: repeated park, collapse and move-to-fallback cycles keep every window reachable.
# The side role owns the newest monitor; SIGHUP removes it and SIGUSR2 plugs it in again.
rc_state() { # rc_state APP: "visible monitor-connector" of the window, empty when it is gone
	"$SHALEC_BIN" query --windows | RC_APP="$1" python3 -c '
import json, os, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}.get(os.environ["RC_APP"])
if w:
    print(int(w["visible"]), w["monitor"]["name"])
'
}
rc_is() { # rc_is APP "visible monitor-name"
	[ "$(rc_state "$1")" = "$2" ]
}
rc_role_live() {
	"$SHALEC_BIN" query -R --json | grep -q '"name":"rcside".*"status":"live"'
}
rc_ident() { # rc_ident INDEX: identity of the monitor at that index
	"$SHALEC_BIN" query -M --json | RC_I="$1" python3 -c '
import json, os, sys
i = json.load(sys.stdin)[int(os.environ["RC_I"])]["identity"]
print("%s:%s:%s" % (i["make"], i["model"], i["serial"]))
'
}

rc_first=$("$SHALEC_BIN" query -M | sed -n 1p)
rc_side=$("$SHALEC_BIN" query -M | sed -n 3p)
"$SHALEC_BIN" group -r rcmain "$(rc_ident 0)" || fail "role cycles: group -r rcmain failed"
"$SHALEC_BIN" group -r rcside "$(rc_ident 2)" || fail "role cycles: group -r rcside failed"
"$SHALEC_BIN" monitor -f "$rc_first" || fail "role cycles: focus first failed"
SHALE_HEADLESS_APP_ID=RcMain "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"
"$SHALEC_BIN" monitor -f "$rc_side" || fail "role cycles: focus side failed"
SHALE_HEADLESS_APP_ID=RcSide "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
CLIENT_PID2=$!
wait_for_mapped_client "$CLIENT_LOG2"

for rc_policy in park collapse move_to_fallback; do
	"$SHALEC_BIN" group --policy rcside "$rc_policy" --fallback rcside rcmain ||
		fail "role cycles: policy $rc_policy failed"
	for rc_n in 1 2 3; do
		rc_tag="role cycles: $rc_policy $rc_n"
		# A parked monitor stays in query -M, so no monitor count tells the unplug is done.
		kill -HUP "$SHALE_PID" || fail "$rc_tag: SIGHUP failed"
		rc_home=$rc_first
		[ "$rc_policy" = park ] && rc_home=$rc_side # it stays on its own parked monitor
		wait_until "$rc_tag: window hidden after the unplug" 5 rc_is RcSide "0 $rc_home"
		[ -n "$(rc_state RcMain)" ] || fail "$rc_tag: RcMain lost"
		wait_until "$rc_tag: focus after the unplug" 3 focus_valid
		if [ "$rc_policy" = park ]; then
			# A parked monitor has no screen: focus on it is rejected.
			"$SHALEC_BIN" monitor -f "$rc_side" 2>/dev/null &&
				fail "$rc_tag: focus of a parked monitor was accepted"
			[ "$("$SHALEC_BIN" query -M -m focused)" != "$rc_side" ] ||
				fail "$rc_tag: focus moved to the parked monitor"
		fi
		kill -USR2 "$SHALE_PID" || fail "$rc_tag: SIGUSR2 failed"
		if [ "$rc_policy" = move_to_fallback ]; then
			# Only a reclaim sends the desktops back.
			wait_until "$rc_tag: role live again" 5 rc_role_live
			rc_is RcSide "0 $rc_first" || fail "$rc_tag: desktop returned without a reclaim"
			"$SHALEC_BIN" group -m rcside "$(rc_ident 2)" || fail "$rc_tag: reclaim failed"
		fi
		# The reclaimed desktops join the ring behind the new monitor's own desktop, so a
		# window of a permanent move is on the monitor but not shown.
		rc_want="1 $rc_side"
		[ "$rc_policy" = move_to_fallback ] && rc_want="0 $rc_side"
		wait_until "$rc_tag: window back on the side monitor" 5 rc_is RcSide "$rc_want"
		wait_until "$rc_tag: focus after the return" 3 focus_valid
	done
done

kill "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
wait "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
CLIENT_PID=""
CLIENT_PID2=""

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish contract_three_monitor
