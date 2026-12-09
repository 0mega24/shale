# wm subject: status report, state dump, removed load-state, and bind/unbind/binds.

out=$("$SHALEC_BIN" wm -g)
case "$out" in
	WM*) ;;
	*) fail "wm -g expected a report-shaped string starting with 'WM' (docs/ipc.md's bspwm-style report grammar), got '$out'" ;;
esac

EXPECT_FAIL_CONTAINS="unknown wm flag '--load-state'"
expect_fail "wm --load-state was removed (shale-w7x)" "$SHALEC_BIN" wm --load-state x

out=$("$SHALEC_BIN" wm -d)
case "$out" in
	*'"version":2'*'"type":"state"'*'"tree"'*'"config"'*'"rules"'*'"bindings"'*'"monitors"'*) ;;
	*) fail "wm -d expected a full state JSON object, got '$out'" ;;
esac

out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+space -- shalec easymotion"*) ;;
	*) fail "default wm --binds should contain super+space easymotion binding, got '$out'" ;;
esac

# wm -r resets the runtime config/rule/bind stores in place without
# touching the tree or any client connection (docs/ipc.md's note on -r/-R).
# The compiled-in default is "2" (config.sh depends on the same constant);
# don't re-read the live value here since test/contract/config.sh already
# left border_width at "7" by this point in the run.
default_border_width=2
"$SHALEC_BIN" config border_width 31 || fail "config border_width 31 (pre wm -r) failed"
"$SHALEC_BIN" wm --bind "super+z" -- sh -c 'echo restart-probe' \
	|| fail "wm --bind super+z (pre wm -r) failed"
"$SHALEC_BIN" rule -a RestartProbe state=floating || fail "rule -a RestartProbe (pre wm -r) failed"

"$SHALEC_BIN" wm -r || fail "wm -r (restart, reset in place) failed"

out=$("$SHALEC_BIN" config border_width)
[ "$out" = "$default_border_width" ] \
	|| fail "wm -r expected config border_width to reset to '$default_border_width', got '$out'"
out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+z"*) fail "wm -r expected the bind table to be cleared, still shows 'super+z': got '$out'" ;;
	*) ;;
esac
case "$out" in
	*"super+space -- shalec easymotion"*) ;;
	*) fail "wm -r expected default super+space easymotion binding to be restored, got '$out'" ;;
esac
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*RestartProbe*) fail "wm -r expected the rule store to be cleared, still shows 'RestartProbe': got '$out'" ;;
	*) ;;
esac

"$SHALEC_BIN" wm --bind "super+q" -- sh -c 'echo hi' || fail "wm --bind failed"
"$SHALEC_BIN" wm --bind "super+r:h" -- sh -c 'echo resize-left' || fail "wm --bind locked chain failed"
"$SHALEC_BIN" wm --bind "~super+space" -- sh -c 'echo replay' || fail "wm --bind replay failed"
"$SHALEC_BIN" wm --bind "@space" -- sh -c 'echo release' || fail "wm --bind release failed"
out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+q"*) ;;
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
