# monitor subject: focus, workspaces, swap, rename, scale and pos for the
# current monitor, with cross-monitor behavior covered separately.

"$SHALEC_BIN" desktop -f chat || fail "desktop -f chat failed"
out=$("$SHALEC_BIN" query -T)
[ "$out" = '{"version":3,"type":"tree","root":null}' ] ||
	fail "query -T on empty focused desktop chat expected empty-tree wrapper, got '$out'"
two=$("$SHALEC_BIN" query -D)
# A swap exchanges the windows. The desktops stay where they are.
"$SHALEC_BIN" desktop phase3 -s chat || fail "desktop phase3 -s chat failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "$two" ] || fail "query -D after desktop -s chat expected '$two', got '$out'"
"$SHALEC_BIN" desktop phase3 -s chat || fail "desktop -s restore failed"
"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 restore failed"

"$SHALEC_BIN" monitor -f focused || fail "monitor -f focused failed"

"$SHALEC_BIN" monitor -n eDP-1 || fail "monitor -n eDP-1 before bspwm desktop ring failed"
# A line takes the name that a command gave.
workspaces 'for n in ("1234567890"):gmatch(".") do workspace(n, {"eDP-1"}) end'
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
[ "$out" = '{"version":3,"type":"tree","root":null}' ] ||
	fail "workspace 2 should have an independent empty tree, got '$out'"
"$SHALEC_BIN" workspace -f 1 || fail "workspace -f 1 failed"
out=$("$SHALEC_BIN" query -T)
[ "$out" = "$workspace_1_tree" ] \
	|| fail "workspace 1 should keep its own BSP tree after switching away, got '$out'"
workspaces 'workspace("phase3", {"any"})'
"$SHALEC_BIN" desktop --add-void || fail "desktop --add-void (for the sizes) failed"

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
