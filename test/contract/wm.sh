# wm subject: status report, load-state placeholder, and bind/unbind/binds.

out=$("$SHALEC_BIN" wm -g)
case "$out" in
	WM*) ;;
	*) fail "wm -g expected a report-shaped string starting with 'WM' (docs/ipc.md's bspwm-style report grammar), got '$out'" ;;
esac

EXPECT_FAIL_CONTAINS="could not open"
expect_fail "wm --load-state on a missing file" "$SHALEC_BIN" wm --load-state "$XDG_RUNTIME_DIR/nonexistent-state.json"

out=$("$SHALEC_BIN" wm -d)
case "$out" in
	*'"version":2'*'"type":"state"'*'"tree"'*'"config"'*'"rules"'*'"bindings"'*'"monitors"'*) ;;
	*) fail "wm -d expected a full state JSON object, got '$out'" ;;
esac

# Round trip: mutate config/rules/bindings/desktop ring, dump, mutate again,
# then load the first dump back and confirm it actually took. Capture the
# live desktop ring first (desktop.sh, which runs before this fragment,
# renames the sole default desktop to "phase3") so it can be restored
# exactly for any fragment after this one in its family.
orig_desktop_ring=$("$SHALEC_BIN" query -D)
orig_border_width=$("$SHALEC_BIN" config border_width)
"$SHALEC_BIN" config border_width 19 || fail "config border_width 19 (pre dump-state) failed"
"$SHALEC_BIN" rule -a StateProbe state=floating || fail "rule -a StateProbe (pre dump-state) failed"
"$SHALEC_BIN" wm --bind "super+y" -- sh -c 'echo state-probe' \
	|| fail "wm --bind super+y (pre dump-state) failed"
"$SHALEC_BIN" monitor -d state-a state-b || fail "monitor -d state-a state-b (pre dump-state) failed"

STATE_FILE="$XDG_RUNTIME_DIR/state.json"
"$SHALEC_BIN" wm -d > "$STATE_FILE" || fail "wm -d redirected to file failed"

"$SHALEC_BIN" config border_width 3 || fail "config border_width 3 (post dump-state) failed"
"$SHALEC_BIN" rule -r all || fail "rule -r all (post dump-state) failed"
"$SHALEC_BIN" wm --unbind "super+y" || fail "wm --unbind super+y (post dump-state) failed"
"$SHALEC_BIN" monitor -d only-c || fail "monitor -d only-c (post dump-state) failed"

"$SHALEC_BIN" wm --load-state "$STATE_FILE" || fail "wm --load-state $STATE_FILE failed"

out=$("$SHALEC_BIN" config border_width)
[ "$out" = "19" ] || fail "wm --load-state expected border_width 19, got '$out'"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*StateProbe*) ;;
	*) fail "wm --load-state expected rule StateProbe restored, got '$out'" ;;
esac
out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+y -- sh -c echo state-probe"*) ;;
	*) fail "wm --load-state expected super+y binding restored, got '$out'" ;;
esac
out=$("$SHALEC_BIN" query -D)
[ "$out" = "state-a
state-b" ] || fail "wm --load-state expected desktop ring state-a/state-b restored, got '$out'"

# Clean up the probe state so later fragments see what they expect.
"$SHALEC_BIN" config border_width "$orig_border_width" \
	|| fail "config border_width restore (post load-state) failed"
"$SHALEC_BIN" rule -r all || fail "rule -r all (post load-state) failed"
"$SHALEC_BIN" wm --unbind "super+y" || fail "wm --unbind super+y (post load-state) failed"
"$SHALEC_BIN" monitor -d $orig_desktop_ring \
	|| fail "monitor -d (desktop ring restore, post load-state) failed"

# A config entry that config_set refuses is dropped on load, and the log names it.
sed 's/"config":{"global":{/&"no_such.key":"5",/' "$STATE_FILE" >"$STATE_FILE.bad"
"$SHALEC_BIN" wm --load-state "$STATE_FILE.bad" || fail "wm --load-state with a bad config entry failed"
grep -q "no_such.key" "$SHALE_LOG" || fail "wm --load-state did not log the dropped no_such.key entry"
"$SHALEC_BIN" config border_width "$orig_border_width" \
	|| fail "config border_width restore (post bad load-state) failed"
"$SHALEC_BIN" rule -r all || fail "rule -r all (post bad load-state) failed"
"$SHALEC_BIN" wm --unbind "super+y" || fail "wm --unbind super+y (post bad load-state) failed"
"$SHALEC_BIN" monitor -d $orig_desktop_ring \
	|| fail "monitor -d (desktop ring restore, post bad load-state) failed"

EXPECT_FAIL_CONTAINS="not a shale state dump"
BAD_STATE_FILE="$XDG_RUNTIME_DIR/bad-state.json"
printf '{"version":2,"type":"tree","root":null}' > "$BAD_STATE_FILE"
expect_fail "wm --load-state on a non-state JSON file" "$SHALEC_BIN" wm --load-state "$BAD_STATE_FILE"

# shale-bf9.9.1: a ring over the 32-name limit is refused whole, not cut to 32.
ring_before=$("$SHALEC_BIN" query -D)
EXPECT_FAIL_CONTAINS="has more than 32 desktops"
printf '{"version":2,"type":"state","monitors":[{"name":"x","desktops":[%s"d"]}]}' \
	"$(printf '"d%s",' $(seq 32))" > "$BAD_STATE_FILE"
expect_fail "wm --load-state with 33 desktops on a monitor" "$SHALEC_BIN" wm --load-state "$BAD_STATE_FILE"
[ "$("$SHALEC_BIN" query -D)" = "$ring_before" ] || fail "refused load-state changed the desktop ring"
long64=$(printf "%064d" 0)
EXPECT_FAIL_CONTAINS="is too long"
printf '{"version":2,"type":"state","monitors":[{"name":"x","desktops":["%s"]}]}' "$long64" > "$BAD_STATE_FILE"
expect_fail "wm --load-state with a 64-byte desktop name" "$SHALEC_BIN" wm --load-state "$BAD_STATE_FILE"
printf '{"version":2,"type":"state","bindings":[{"combo":"super+z","command":["%s"]}]}' "$(printf "%0256d" 0)" > "$BAD_STATE_FILE"
expect_fail "wm --load-state with a 256-byte binding argument" "$SHALEC_BIN" wm --load-state "$BAD_STATE_FILE"
printf '{"version":2,"type":"state","rules":[{"pattern":"%s","options":""}]}' "$(printf "%0256d" 0)" > "$BAD_STATE_FILE"
expect_fail "wm --load-state with a 256-byte rule pattern" "$SHALEC_BIN" wm --load-state "$BAD_STATE_FILE"
[ "$("$SHALEC_BIN" query -D)" = "$ring_before" ] || fail "refused load-state changed the desktop ring"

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
