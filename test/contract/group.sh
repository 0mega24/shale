# group subject: hybrid workspace groups & dynamic monitor policy
# (Phase 4d, prd-hybrid-workspace-groups.md / plan-hybrid-workspace-groups.md).
# Exercises role/group declaration parity (Lua vs shalec), group activation,
# park policy + explicit reclaim, and collapse-onto-fallback merge, over the
# real headless multi-output harness (SIGUSR2/SIGHUP, see
# contract/monitor_hotplug.sh for the underlying mechanism).
#
# Identity-based reconnect restore (collapse auto-restore, PRD Acceptance
# Criterion 3) is not exercised here yet. A re-added headless output takes the
# lowest free HEADLESS-N name, so add_monitor after remove_monitor brings back the
# same identity (see monitor_hotplug.sh).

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
subscribe_ready "$SUB_PID"

add_monitor

extra_identity=$("$SHALEC_BIN" query -M --json |
	sed -n 's/.*"identity":{"make":"\([^"]*\)","model":"\([^"]*\)","serial":"\([^"]*\)"}.*/\1:\2:\3/p' |
	grep -v "^${base_identity}\$" | head -n1)
[ -n "$extra_identity" ] || fail "group.sh: could not extract second headless monitor's identity"

"$SHALEC_BIN" group -r remote "$extra_identity" ||
	fail "group -r remote <identity> failed"
"$SHALEC_BIN" group --policy remote park ||
	fail "group --policy remote park failed"

# A role name that another monitor holds is rejected: one name, one role.
EXPECT_FAIL_CONTAINS="already bound"
expect_fail "group -r base <remote identity>" "$SHALEC_BIN" group -r base "$extra_identity"
EXPECT_FAIL_CONTAINS="role name is empty" # it would match each window with no role
expect_fail "group -r '' <identity>" "$SHALEC_BIN" group -r "" x:y:z
EXPECT_FAIL_CONTAINS="role name 'a:b' has a ':'" # role:desktop and the config keys split there
expect_fail "group -r a:b <identity>" "$SHALEC_BIN" group -r a:b x:y:z
base_role_count=$("$SHALEC_BIN" query -R --json | grep -o '"name":"base"' | wc -l)
[ "$base_role_count" -eq 1 ] || fail "query -R --json expected one role named 'base', got $base_role_count"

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

# shale-l424: a new name for the same monitor keeps the policy and the fallback of the role, and the
# groups and fallbacks that name the role follow.
"$SHALEC_BIN" group --policy remote collapse --fallback remote base ||
	fail "group --policy remote collapse --fallback remote base failed"
"$SHALEC_BIN" config -r remote window_gap 33 || fail "config -r remote window_gap failed"
long_key="scratchpad.profile_$(printf 'x%.0s' $(seq 96))" # one byte too long under "remote2"
"$SHALEC_BIN" config -r remote "$long_key" kept || fail "config -r remote <long key> failed"
"$SHALEC_BIN" group -r base2 "$base_identity" -r remote2 "$extra_identity" ||
	fail "group -r with new names failed"
roles_json=$("$SHALEC_BIN" query -R --json)
case "$roles_json" in
	*'"name":"remote2"'*'"policy":"collapse","fallback_role":"base2"'*) ;;
	*) fail "a renamed role lost its policy or its fallback, got '$roles_json'" ;;
esac
groups_json=$("$SHALEC_BIN" query -G --json)
case "$groups_json" in
	*'"role":"base2"'*'"role":"remote2"'*) ;;
	*) fail "group 'both' did not follow the renamed roles, got '$groups_json'" ;;
esac
out="$("$SHALEC_BIN" config -r remote2 window_gap) $("$SHALEC_BIN" config -r remote window_gap 2>&1)"
case "$out" in
	"33 "*33*) fail "a renamed role left its config under the old name, got '$out'" ;;
	"33 "*) ;;
	*) fail "a renamed role lost its config, got '$out'" ;;
esac
"$SHALEC_BIN" group -r base "$base_identity" -r remote "$extra_identity" --policy remote park ||
	fail "group -r with the old names failed"
out=$("$SHALEC_BIN" config -r remote "$long_key" 2>&1)
[ "$out" = kept ] || fail "a rename lost the setting that does not fit the new name, got '$out'"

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

wait_until "group.sh: subscribe never saw a role_park event after disconnect" 5 grep -q '"event":"role_park"' "$SUB_OUT" ||
	cat "$SUB_OUT" >&2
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
subscribe_ready "$SUB_PID"

"$SHALEC_BIN" group -m remote "$base_identity" ||
	fail "group -m remote <base identity> (reclaim) failed"

wait_until "group.sh: subscribe never saw a role_restore event after reclaim" 5 grep -q '"event":"role_restore"' "$SUB_OUT" ||
	cat "$SUB_OUT" >&2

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
