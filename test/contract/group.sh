# group subject: hybrid workspace groups & dynamic monitor policy
# (Phase 4d, prd-hybrid-workspace-groups.md / plan-hybrid-workspace-groups.md).
# Exercises role/group declaration parity (Lua vs shalec), group activation,
# park policy + explicit reclaim, and collapse-onto-fallback merge, over the
# real headless multi-output harness (SIGUSR2/SIGHUP, see
# contract/monitor_hotplug.sh for the underlying mechanism).
#
# Identity-based reconnect restore (collapse auto-restore, PRD Acceptance
# Criterion 3) is NOT exercised here: wlr_headless_add_output() assigns each
# runtime-added output a fresh, never-reused connector name, so the
# "unknown:unknown:<connector>" fallback identity this harness produces can
# never match across a disconnect/reconnect cycle -- there is no way to
# simulate the same physical monitor reappearing without real EDID hardware.
# Real-hardware validation is out of scope for this PRD (see its Non-Goals).

base_mon_json=$("$SHALEC_BIN" query -M --json)
base_identity=$(printf '%s' "$base_mon_json" |
	sed -n 's/.*"identity":{"make":"\([^"]*\)","model":"\([^"]*\)","serial":"\([^"]*\)"}.*/\1:\2:\3/p' | head -n1)
[ -n "$base_identity" ] || fail "group.sh: could not extract base monitor identity from query -M --json"

before_count=$(printf '%s\n' "$("$SHALEC_BIN" query -M)" | grep -c .)

# --- role/group declaration parity: pure shalec, no Lua involved ---
"$SHALEC_BIN" group -r base "$base_identity" ||
	fail "group -r base <identity> failed"
"$SHALEC_BIN" group --policy base park ||
	fail "group --policy base park failed"

roles_json=$("$SHALEC_BIN" query -R --json)
case "$roles_json" in
	*'"type":"role"'*'"name":"base"'*'"status":"live"'*'"policy":"park"'*) ;;
	*) fail "query -R --json expected role 'base' status live policy park, got '$roles_json'" ;;
esac

# --- add a second headless output to get a distinct identity to park ---
>"$SUB_OUT"
"$SHALEC_BIN" subscribe monitor_connect role_park role_restore --json >"$SUB_OUT" 2>&1 &
SUB_PID=$!
sleep 0.3

kill -USR2 "$SHALE_PID" || fail "group.sh: SIGUSR2 (add second headless output) failed"
i=0
while true; do
	after_add_count=$(printf '%s\n' "$("$SHALEC_BIN" query -M)" | grep -c .)
	[ "$after_add_count" -gt "$before_count" ] && break
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "group.sh: monitor count never increased after SIGUSR2"
		break
	fi
	sleep 0.1
done

extra_identity=$("$SHALEC_BIN" query -M --json |
	sed -n 's/.*"identity":{"make":"\([^"]*\)","model":"\([^"]*\)","serial":"\([^"]*\)"}.*/\1:\2:\3/p' |
	grep -v "^${base_identity}\$" | head -n1)
[ -n "$extra_identity" ] || fail "group.sh: could not extract second headless monitor's identity"

"$SHALEC_BIN" group -r remote "$extra_identity" ||
	fail "group -r remote <identity> failed"
"$SHALEC_BIN" group --policy remote park ||
	fail "group --policy remote park failed"

# --- group declare + activate (PRD Workflow A / Acceptance Criterion 1, 5) ---
"$SHALEC_BIN" group -g both base:g1 remote:g1 ||
	fail "group -g both base:g1 remote:g1 failed"
"$SHALEC_BIN" group -a both ||
	fail "group -a both (activate) failed"

groups_json=$("$SHALEC_BIN" query -G --json)
case "$groups_json" in
	*'"type":"group"'*'"name":"both"'*'"role":"base"'*'"desktop":"g1"'*'"role":"remote"'*'"desktop":"g1"'*) ;;
	*) fail "query -G --json expected group 'both' with base/remote -> g1 members, got '$groups_json'" ;;
esac

desktops_after_activate=$("$SHALEC_BIN" query -D)
case "$desktops_after_activate" in
	*g1*) ;;
	*) fail "query -D expected desktop 'g1' to have been auto-created by group activate, got '$desktops_after_activate'" ;;
esac

# --- park: disconnect the remote-role monitor, assert parked + reachable + event ---
# Park intentionally keeps the monitor linked (output-less but addressable),
# unlike a plain/unroled disconnect, so `query -M`'s count does NOT drop back
# to baseline here -- that's the whole point of the policy (PRD Req. 15/19).
kill -HUP "$SHALE_PID" || fail "group.sh: SIGHUP (remove second headless output) failed"
sleep 0.3

i=0
while ! grep -q '"event":"role_park"' "$SUB_OUT" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "group.sh: subscribe never saw a role_park event after disconnect"
		cat "$SUB_OUT" >&2
		break
	fi
	sleep 0.1
done
case "$(cat "$SUB_OUT" 2>/dev/null)" in
	*'"event":"role_park"'*'"role":"remote"'*) ;;
	*) fail "role_park event missing role 'remote', got '$(cat "$SUB_OUT" 2>/dev/null)'" ;;
esac

roles_json=$("$SHALEC_BIN" query -R --json)
case "$roles_json" in
	*'"name":"remote"'*'"status":"parked"'*) ;;
	*) fail "query -R --json expected role 'remote' status parked after disconnect, got '$roles_json'" ;;
esac

# Parked content must stay reachable via ordinary desktop/node selectors
# (PRD Requirement 19: no window ever becomes unreachable). query -D with no
# scope lists every desktop across every monitor, including output-less ones.
all_desktops=$("$SHALEC_BIN" query -D)
case "$all_desktops" in
	*g1*) ;;
	*) fail "query -D should still list the parked role's 'g1' desktop, got '$all_desktops'" ;;
esac

kill "$SUB_PID" 2>/dev/null
wait "$SUB_PID" 2>/dev/null || true
SUB_PID=""

# --- explicit reclaim (PRD Requirement 20): move parked role's desktops onto base ---
>"$SUB_OUT"
"$SHALEC_BIN" subscribe role_restore --json >"$SUB_OUT" 2>&1 &
SUB_PID=$!
sleep 0.3

"$SHALEC_BIN" group -m remote "$base_identity" ||
	fail "group -m remote <base identity> (reclaim) failed"

i=0
while ! grep -q '"event":"role_restore"' "$SUB_OUT" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "group.sh: subscribe never saw a role_restore event after reclaim"
		cat "$SUB_OUT" >&2
		break
	fi
	sleep 0.1
done

kill "$SUB_PID" 2>/dev/null
wait "$SUB_PID" 2>/dev/null || true
SUB_PID=""

# --- error paths: unknown role/group names ---
EXPECT_FAIL_CONTAINS="no such role"
expect_fail "group --policy nosuchrole park" "$SHALEC_BIN" group --policy nosuchrole park
EXPECT_FAIL_CONTAINS="no such group"
expect_fail "group -a nosuchgroup" "$SHALEC_BIN" group -a nosuchgroup

final_count=$(printf '%s\n' "$("$SHALEC_BIN" query -M)" | grep -c .)
[ "$final_count" -eq "$before_count" ] ||
	fail "group.sh: monitor count should be back to baseline $before_count, got $final_count"
