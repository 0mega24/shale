# scratchpad subject: toggle/hide/close/cycle/list-profiles/promote/demote/move. No
# scratchpad window exists in this process here, so most rows exercise the
# parse+exec path against an empty scratchpad list. Real promotion coverage
# is in rule.sh.

"$SHALEC_BIN" config scratchpad.spawn_command "" || fail "disable scratchpad spawn failed"
"$SHALEC_BIN" config scratchpad.profile_music "" || fail "set empty scratchpad profile failed"
"$SHALEC_BIN" scratchpad toggle || fail "scratchpad toggle failed"
"$SHALEC_BIN" scratchpad toggle music || fail "scratchpad toggle profile failed"
"$SHALEC_BIN" scratchpad toggle last || fail "scratchpad toggle last failed"
"$SHALEC_BIN" scratchpad hide || fail "scratchpad hide failed"
"$SHALEC_BIN" scratchpad hide music || fail "scratchpad hide profile failed"
"$SHALEC_BIN" scratchpad hide_focused || fail "scratchpad hide_focused failed"
"$SHALEC_BIN" scratchpad close || fail "scratchpad close failed"
"$SHALEC_BIN" scratchpad close music || fail "scratchpad close profile failed"
"$SHALEC_BIN" scratchpad cycle || fail "scratchpad cycle failed"
"$SHALEC_BIN" scratchpad list-profiles || fail "scratchpad list-profiles failed"
EXPECT_FAIL_CONTAINS="focused window is not a visible scratchpad window"
expect_fail "scratchpad promote" "$SHALEC_BIN" scratchpad promote
EXPECT_FAIL_CONTAINS="no last scratchpad window to promote"
expect_fail "scratchpad promote last" "$SHALEC_BIN" scratchpad promote last
EXPECT_FAIL_CONTAINS="no focused managed window to demote"
expect_fail "scratchpad demote" "$SHALEC_BIN" scratchpad demote

# A toggle that launches a new process must show it on map, rather than
# briefly fading it out and requiring a second toggle. Promotion requires
# a visible scratchpad, so it checks the real pending-spawn/map path.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	scratch_node_count=$(node_count)
	"$SHALEC_BIN" rule -a shale-scratch-regression state=scratch || fail "scratch spawn rule failed"
	"$SHALEC_BIN" config scratchpad.profile_regression \
		"env SHALE_HEADLESS_APP_ID=shale-scratch-regression \"$HEADLESS_CLIENT_BIN\"" || fail "scratch spawn profile failed"
	"$SHALEC_BIN" scratchpad toggle regression || fail "scratch spawn toggle failed"
	scratch_promoted=false
	i=0
	while [ "$i" -lt 50 ]; do
		if "$SHALEC_BIN" scratchpad promote regression >/dev/null 2>&1; then
			scratch_promoted=true
			break
		fi
		i=$((i + 1))
		sleep 0.1
	done
	if [ "$scratch_promoted" = true ]; then
		"$SHALEC_BIN" node -c || fail "close spawned scratch failed"
		wait_for_node_count "$scratch_node_count"
	else
		fail "newly spawned scratchpad was not visible"
		"$SHALEC_BIN" scratchpad close regression >/dev/null 2>&1 || true
	fi
	"$SHALEC_BIN" config scratchpad.profile_regression "" || fail "clear scratch spawn profile failed"
fi
