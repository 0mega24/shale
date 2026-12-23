# wm subject: status report, state dump, and bind/unbind/binds.

out=$("$SHALEC_BIN" wm -g)
case "$out" in
	WM*) ;;
	*) fail "wm -g expected a report-shaped string starting with 'WM' (docs/ipc.md's bspwm-style report grammar), got '$out'" ;;
esac

out=$("$SHALEC_BIN" wm -d)
case "$out" in
	*'"version":2'*'"type":"state"'*'"tree"'*'"config"'*'"rules"'*'"bindings"'*'"monitors"'*) ;;
	*) fail "wm -d expected a full state JSON object, got '$out'" ;;
esac

out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*'{"keys":"super+Tab","command":"shalec overview toggle'*) ;;
	*) fail "default wm --binds should contain super+Tab overview binding, got '$out'" ;;
esac

"$SHALEC_BIN" wm --bind "super+q" -- sh -c 'echo hi' || fail "wm --bind failed"
"$SHALEC_BIN" wm --bind "super+r:h" -- sh -c 'echo resize-left' || fail "wm --bind locked chain failed"
"$SHALEC_BIN" wm --bind "~super+space" -- sh -c 'echo replay' || fail "wm --bind replay failed"
"$SHALEC_BIN" wm --bind "@space" -- sh -c 'echo release' || fail "wm --bind release failed"
out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	'['*'{"keys":"super+q","command":"sh -c echo hi"}'*']') ;;
	*) fail "wm --binds expected to contain 'super+q', got '$out'" ;;
esac
case "$out" in
	*"super+r:h"*"~super+space"*"@space"*) ;;
	*) fail "wm --binds missing chain/replay/release bindings, got '$out'" ;;
esac
"$SHALEC_BIN" wm --unbind "super+q" || fail "wm --unbind failed"
"$SHALEC_BIN" wm --unbind "super+r:h" || fail "wm --unbind locked chain failed"
"$SHALEC_BIN" wm --unbind "~super+space" || fail "wm --unbind replay failed"
"$SHALEC_BIN" wm --unbind "@space" || fail "wm --unbind release failed"
out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+q"*) fail "wm --binds still shows 'super+q' after --unbind" ;;
	*) ;;
esac
# Expected failure: capture the error so it is not mistaken for a real one.
EXPECT_FAIL_CONTAINS="no such binding 'super+q'"
expect_fail "wm --unbind on a non-existent combo" "$SHALEC_BIN" wm --unbind "super+q"
EXPECT_FAIL_CONTAINS="unknown modifier"
expect_fail "wm --bind invalid combo" "$SHALEC_BIN" wm --bind "notamod+q" -- sh -c 'echo bad'
