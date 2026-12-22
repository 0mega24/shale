# shale-y9w.2: 'group -a' switches each member monitor to its desktop but keeps the focused
# monitor: the initiating one. Non-member monitors keep their desktop. A new client maps on the
# initiating monitor.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	add_monitor
	set -- $("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
for m in json.load(sys.stdin):
    print(m["name"], "%(make)s:%(model)s:%(serial)s" % m["identity"])
')
	gf_m1=$1 gf_m3=$5
	"$SHALEC_BIN" group -r gf1 "$2" || fail "group_activate_focus: group -r gf1 failed"
	"$SHALEC_BIN" group -r gf2 "$4" || fail "group_activate_focus: group -r gf2 failed"
	"$SHALEC_BIN" group -r gf3 "$6" || fail "group_activate_focus: group -r gf3 failed"
	"$SHALEC_BIN" group -g gf-fwd gf1:ga gf3:ga || fail "group_activate_focus: group -g gf-fwd failed"
	"$SHALEC_BIN" group -g gf-rev gf3:gb gf1:gb || fail "group_activate_focus: group -g gf-rev failed"
	"$SHALEC_BIN" group -g gf-pop gf3:gp gf2:gp gf1:gp ||
		fail "group_activate_focus: group -g gf-pop failed"
	# No query names a monitor's shown desktop: focus each monitor in turn. Callers set focus after.
	gf_shown() {
		for gf_mon in $("$SHALEC_BIN" query -M); do
			"$SHALEC_BIN" monitor -f "$gf_mon" || fail "group_activate_focus: focus $gf_mon failed"
			printf '%s=%s\n' "$gf_mon" "$("$SHALEC_BIN" query -D -d focused)"
		done
	}
	gf_desk_of() {
		for gf_pair in $(gf_shown); do
			[ "${gf_pair%%=*}" = "$1" ] && echo "${gf_pair#*=}"
		done
	}
	# A populated group: a window on each member desktop.
	"$SHALEC_BIN" group -a gf-pop || fail "group_activate_focus: group -a gf-pop failed"
	SHALE_HEADLESS_APP_ID=GfPop "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"

	for gf_from in $("$SHALEC_BIN" query -M); do
		for gf_group in gf-fwd gf-rev gf-pop; do
			gf_before=$(gf_shown)
			"$SHALEC_BIN" monitor -f "$gf_from" || fail "group_activate_focus: focus $gf_from failed"
			"$SHALEC_BIN" group -a "$gf_group" || fail "group_activate_focus: group -a $gf_group failed"
			gf_focused=$("$SHALEC_BIN" query -M -m focused)
			[ "$gf_focused" = "$gf_from" ] ||
				fail "group_activate_focus: $gf_group from $gf_from focused $gf_focused"
			wait_until "group_activate_focus: $gf_group from $gf_from" 3 focus_valid
			# The middle monitor is a member only of gf-pop.
			case "$gf_group" in
			gf-pop) ;;
			*)
				for gf_pair in $gf_before; do
					[ "${gf_pair%%=*}" = "$gf_m1" ] || [ "${gf_pair%%=*}" = "$gf_m3" ] ||
						[ "$(gf_desk_of "${gf_pair%%=*}")" = "${gf_pair#*=}" ] ||
						fail "group_activate_focus: $gf_group from $gf_from changed non-member $gf_pair"
				done
				;;
			esac
		done
	done

	# The 1-to-3-to-1 case: from monitor 1, a group listed 3 then 1 keeps monitor 1 focused,
	# and a new client maps there.
	"$SHALEC_BIN" monitor -f "$gf_m1" || fail "group_activate_focus: focus $gf_m1 failed"
	"$SHALEC_BIN" group -a gf-rev || fail "group_activate_focus: group -a gf-rev failed"
	SHALE_HEADLESS_APP_ID=GfNew "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"
	gf_new_on=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print([w["monitor"]["name"] for w in json.load(sys.stdin) if w["app_id"] == "GfNew"][0])')
	[ "$gf_new_on" = "$gf_m1" ] || fail "group_activate_focus: new client on $gf_new_on, not $gf_m1"
	[ "$("$SHALEC_BIN" query -M -m focused)" = "$gf_m1" ] ||
		fail "group_activate_focus: focus left $gf_m1 after the new client"
	[ "$(gf_desk_of "$gf_m3")" = gb ] || fail "group_activate_focus: $gf_m3 does not show gb"

	kill "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
fi
