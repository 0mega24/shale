# monitor subject: focus/desktop-ring mutation/rename/scale/pos for the
# current monitor, with cross-monitor behavior covered separately.

"$SHALEC_BIN" monitor -a web chat || fail "monitor -a web chat failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "phase3
web
chat" ] || fail "query -D after monitor -a expected phase3/web/chat, got '$out'"
"$SHALEC_BIN" desktop -f web || fail "desktop -f web after monitor -a failed"
out=$("$SHALEC_BIN" query -T)
[ "$out" = '{"version":2,"type":"tree","root":null}' ] ||
	fail "query -T on empty focused desktop web expected empty-tree wrapper, got '$out'"
"$SHALEC_BIN" desktop -r || fail "desktop -r on empty focused desktop web failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "phase3
chat" ] || fail "query -D after removing web expected phase3/chat, got '$out'"
"$SHALEC_BIN" monitor -o chat phase3 || fail "monitor -o chat phase3 failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "chat
phase3" ] || fail "query -D after monitor -o chat phase3 expected chat/phase3, got '$out'"
"$SHALEC_BIN" monitor -o phase3 chat || fail "monitor -o phase3 chat restore failed"
EXPECT_FAIL_CONTAINS="duplicate desktop"
expect_fail "monitor -o duplicate desktop" "$SHALEC_BIN" monitor -o phase3 phase3
EXPECT_FAIL_CONTAINS="reorder requires exactly"
expect_fail "monitor -o missing desktop" "$SHALEC_BIN" monitor -o phase3
# A swap exchanges the windows. The desktops stay where they are.
"$SHALEC_BIN" desktop phase3 -s chat || fail "desktop phase3 -s chat failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "phase3
chat" ] || fail "query -D after desktop -s chat expected phase3/chat, got '$out'"
"$SHALEC_BIN" desktop phase3 -s chat || fail "desktop -s restore failed"
"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 restore failed"

EXPECT_FAIL_CONTAINS="no such desktop"
expect_fail "monitor -o unknown desktop" "$SHALEC_BIN" monitor -o phase3 web
"$SHALEC_BIN" monitor -s focused || fail "monitor -s focused failed"
EXPECT_FAIL_CONTAINS="no such monitor"
expect_fail "monitor -s unknown monitor" "$SHALEC_BIN" monitor -s nonexistent

"$SHALEC_BIN" monitor -f focused || fail "monitor -f focused failed"

"$SHALEC_BIN" monitor -d phase3-mon || fail "monitor -d phase3-mon failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "phase3-mon" ] || fail "query -D after monitor -d expected 'phase3-mon', got '$out'"

"$SHALEC_BIN" monitor -n eDP-1 || fail "monitor -n eDP-1 before bspwm desktop ring failed"
"$SHALEC_BIN" monitor eDP-1 -d 1 2 3 4 5 6 7 8 9 0 \
	|| fail "monitor eDP-1 -d 1 2 3 4 5 6 7 8 9 0 failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "1
2
3
4
5
6
7
8
9
0" ] || fail "query -D after bspwm desktop ring expected 1..0, got '$out'"
workspace_1_tree=$("$SHALEC_BIN" query -T)
"$SHALEC_BIN" workspace -f 2 || fail "workspace -f 2 failed"
out=$("$SHALEC_BIN" query -T)
[ "$out" = '{"version":2,"type":"tree","root":null}' ] ||
	fail "workspace 2 should have an independent empty tree, got '$out'"
"$SHALEC_BIN" workspace -f 1 || fail "workspace -f 1 failed"
out=$("$SHALEC_BIN" query -T)
[ "$out" = "$workspace_1_tree" ] \
	|| fail "workspace 1 should keep its own BSP tree after switching away, got '$out'"
"$SHALEC_BIN" monitor -d phase3 || fail "monitor -d phase3 (restore) failed"

"$SHALEC_BIN" monitor -n mon0 || fail "monitor -n mon0 failed"
out=$("$SHALEC_BIN" query -M)
[ "$out" = "mon0" ] || fail "query -M after monitor -n expected 'mon0', got '$out'"

# Regression coverage: a monitor's rectangle used to be a second,
# independently-maintained copy of a single global layout box that only
# ever grew (refreshed when a new output bound) and never shrank back down
# on a resize/rescale of an existing output. shale_output_update_monitor_rect
# now recomputes only the changed output's own monitor rectangle, so a
# shrink must actually retile smaller, not stick at the larger size. Must
# run before monitor --scale below, which changes the reported logical size.
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"width":1280,"height":720'*) ;;
	*) fail "query -T before monitor --mode expected the default 1280x720, got '$out'" ;;
esac
"$SHALEC_BIN" monitor --mode 640x480 || fail "monitor --mode 640x480 (shrink) failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"width":640,"height":480'*) ;;
	*) fail "query -T after monitor --mode 640x480 expected a real shrink to 640x480, got '$out'" ;;
esac
"$SHALEC_BIN" monitor --mode 1280x720 || fail "monitor --mode 1280x720 (grow back) failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"width":1280,"height":720'*) ;;
	*) fail "query -T after monitor --mode 1280x720 expected to grow back to 1280x720, got '$out'" ;;
esac

EXPECT_FAIL_CONTAINS="from 0.5 to 8.0"
expect_fail "monitor --scale 0.25 (below the supported range)" \
	"$SHALEC_BIN" monitor --scale 0.25
"$SHALEC_BIN" monitor --scale 1.5 || fail "monitor --scale 1.5 failed"
out=$("$SHALEC_BIN" query -M --json)
case "$out" in
	*'"scale":1.5000'*'"width":853,"height":480'*) ;;
	*) fail "monitor --scale 1.5 should give a 853x480 logical output, got '$out'" ;;
esac
"$SHALEC_BIN" monitor --scale 2 || fail "monitor --scale 2 failed"
"$SHALEC_BIN" monitor --pos 0,0 || fail "monitor --pos 0,0 failed"
out=$("$SHALEC_BIN" query -M --json)
case "$out" in
	*'"scale":2.0000'*'"enabled":true'*) ;;
	*) fail "monitor JSON should expose scale/enabled state, got '$out'" ;;
esac
"$SHALEC_BIN" monitor --transform 90 || fail "monitor --transform 90 failed"
out=$("$SHALEC_BIN" query -M --json)
case "$out" in
	*'"transform":"90"'*) ;;
	*) fail "monitor JSON should expose transform 90, got '$out'" ;;
esac
"$SHALEC_BIN" monitor --transform normal --scale 1 \
	|| fail "monitor transform/scale restore failed"
EXPECT_FAIL_CONTAINS="last enabled output"
expect_fail "monitor must reject disabling the final output" \
	"$SHALEC_BIN" monitor --enabled false
