# shale-y9w.2: 'workspace -a' switches each member monitor to its subspace but keeps the focused
# monitor: the initiating one. Non-member monitors keep their subspace. A new client maps on the
# initiating monitor.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	add_monitor
	gf_m1=HEADLESS-1 gf_m3=HEADLESS-3
	workspaces 'local a, b, c = {"HEADLESS-1"}, {"HEADLESS-2"}, {"HEADLESS-3"}
workspace("gf-fwd", a, c) workspace("gf-rev", c, a) workspace("gf-pop", c, b, a) workspace("other", b)'
	# No query names a monitor's shown subspace: focus each monitor in turn. Callers set focus after.
	gf_shown() {
		for gf_mon in $("$SHALEC_BIN" query -M); do
			"$SHALEC_BIN" monitor -f "$gf_mon" || fail "workspace_activate_focus: focus $gf_mon failed"
			printf '%s=%s\n' "$gf_mon" "$("$SHALEC_BIN" query --subspaces -w focused)"
		done
	}
	gf_desk_of() {
		for gf_pair in $(gf_shown); do
			[ "${gf_pair%%=*}" = "$1" ] && echo "${gf_pair#*=}"
		done
	}
	# A workspace with a window.
	"$SHALEC_BIN" workspace -a gf-pop || fail "workspace_activate_focus: workspace -a gf-pop failed"
	SHALE_HEADLESS_APP_ID=GfPop "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"

	for gf_from in $("$SHALEC_BIN" query -M); do
		for gf_workspace in gf-fwd gf-rev gf-pop; do
			gf_before=$(gf_shown)
			"$SHALEC_BIN" monitor -f "$gf_from" || fail "workspace_activate_focus: focus $gf_from failed"
			"$SHALEC_BIN" workspace -a "$gf_workspace" || fail "workspace_activate_focus: workspace -a $gf_workspace failed"
			gf_focused=$("$SHALEC_BIN" query -M -m focused)
			[ "$gf_focused" = "$gf_from" ] ||
				fail "workspace_activate_focus: $gf_workspace from $gf_from focused $gf_focused"
			wait_until "workspace_activate_focus: $gf_workspace from $gf_from" 3 focus_valid
			# The middle monitor is a member only of gf-pop.
			case "$gf_workspace" in
			gf-pop) ;;
			*)
				for gf_pair in $gf_before; do
					[ "${gf_pair%%=*}" = "$gf_m1" ] || [ "${gf_pair%%=*}" = "$gf_m3" ] ||
						[ "$(gf_desk_of "${gf_pair%%=*}")" = "${gf_pair#*=}" ] ||
						fail "workspace_activate_focus: $gf_workspace from $gf_from changed non-member $gf_pair"
				done
				;;
			esac
		done
	done

	# The 1-to-3-to-1 case: from monitor 1, a workspace listed 3 then 1 keeps monitor 1 focused,
	# and a new client maps there.
	"$SHALEC_BIN" monitor -f "$gf_m1" || fail "workspace_activate_focus: focus $gf_m1 failed"
	"$SHALEC_BIN" workspace -a gf-rev || fail "workspace_activate_focus: workspace -a gf-rev failed"
	SHALE_HEADLESS_APP_ID=GfNew "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"
	gf_new_on=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print([w["monitor"]["name"] for w in json.load(sys.stdin) if w["app_id"] == "GfNew"][0])')
	[ "$gf_new_on" = "$gf_m1" ] || fail "workspace_activate_focus: new client on $gf_new_on, not $gf_m1"
	[ "$("$SHALEC_BIN" query -M -m focused)" = "$gf_m1" ] ||
		fail "workspace_activate_focus: focus left $gf_m1 after the new client"
	[ "$(gf_desk_of "$gf_m3")" = gf-rev ] || fail "workspace_activate_focus: $gf_m3 does not show gf-rev"

	kill "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
fi
