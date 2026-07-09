# scratchpad subject: toggle/hide/close/cycle/list-profiles, and the
# Phase 5 promote deferred error. No scratchpad window exists in this
# process (real capture needs a rule-driven app_id match, see
# docs/ipc.md), so these exercise the parse+exec path against an empty
# scratchpad list.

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
EXPECT_FAIL_CONTAINS="scratchpad promote requires Phase 5"
expect_fail "scratchpad promote" "$SHALEC_BIN" scratchpad promote
expect_fail "scratchpad promote last" "$SHALEC_BIN" scratchpad promote last
