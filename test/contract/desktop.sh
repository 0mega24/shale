# desktop subject: focus/activate/rename/reset/layout plus Phase 5 desktop
# mutation rows covered in the single-monitor contract.

"$SHALEC_BIN" desktop -f focused || fail "desktop -f focused failed"
"$SHALEC_BIN" desktop -a focused || fail "desktop -a focused failed"
"$SHALEC_BIN" desktop -n phase3 || fail "desktop -n phase3 failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "phase3" ] || fail "query -D after desktop rename expected 'phase3', got '$out'"
"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 failed"
"$SHALEC_BIN" desktop -a phase3 || fail "desktop -a phase3 failed"

# query -T's tree JSON has no desktop-layout field (only per-container
# split info), so cycle assertions have to come from the desktop_layout
# event instead, the same way node.sh observes presel via subscribe.
>"$SUB_OUT"
"$SHALEC_BIN" subscribe desktop_layout --json >"$SUB_OUT" 2>&1 &
SUB_PID=$!
subscribe_ready "$SUB_PID"
"$SHALEC_BIN" desktop -l monocle || fail "desktop -l monocle failed"
"$SHALEC_BIN" desktop -l next || fail "desktop -l next failed"
"$SHALEC_BIN" desktop -l prev || fail "desktop -l prev failed"
wait_until "expected 3 desktop_layout events (monocle, next, prev)" 5 count_matches "$SUB_OUT" '"event":"desktop_layout"' 3
# A late duplicate event must still reach SUB_OUT before the exact count below (as in reload.sh).
sleep 0.2
kill "$SUB_PID" 2>/dev/null
SUB_PID=""
lines=$(grep -c '"event":"desktop_layout"' "$SUB_OUT")
[ "$lines" -eq 3 ] || {
	fail "expected 3 desktop_layout events (monocle, next, prev), got $lines"
	cat "$SUB_OUT" >&2
}
sed -n '1p' "$SUB_OUT" | grep -q '"layout":"monocle"' \
	|| fail "desktop -l monocle expected layout=monocle in first desktop_layout event"
sed -n '2p' "$SUB_OUT" | grep -q '"layout":"tiled"' \
	|| fail "desktop -l next from monocle expected layout=tiled in second desktop_layout event"
sed -n '3p' "$SUB_OUT" | grep -q '"layout":"monocle"' \
	|| fail "desktop -l prev from tiled expected layout=monocle in third desktop_layout event"
"$SHALEC_BIN" desktop -l tiled || fail "desktop -l tiled (restore) failed"

"$SHALEC_BIN" desktop -R || fail "desktop -R on empty desktop failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"client":null'*) ;;
	*) fail "query -T after desktop -R expected an empty receptacle leaf, got '$out'" ;;
esac
"$SHALEC_BIN" desktop --add-void focused || fail "desktop --add-void focused failed"
out=$("$SHALEC_BIN" query -T)
void_count=$(printf '%s\n' "$out" | grep -o '"client":null' | wc -l)
[ "$void_count" -ge 2 ] || fail "desktop --add-void expected at least two empty leaves, got $void_count: '$out'"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	out=$("$SHALEC_BIN" query -T)
	void_count_after=$(printf '%s\n' "$out" | grep -o '"client":null' | wc -l)
	[ "$void_count_after" -ge "$void_count" ] ||
		fail "mapped client should not consume void leaves; before=$void_count after=$void_count_after tree='$out'"
	kill "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null || true
	CLIENT_PID=""
	wait_until "desktop --add-void client should unmap before continuing" 5 tree_lacks '"title":"shale-contract-test"'
fi

"$SHALEC_BIN" desktop -m focused || fail "desktop -m focused failed"
"$SHALEC_BIN" desktop -s focused || fail "desktop -s focused failed"
EXPECT_FAIL_CONTAINS="only one monitor exists"
expect_fail "desktop -m nonexistent" "$SHALEC_BIN" desktop -m nonexistent
EXPECT_FAIL_CONTAINS="no such desktop"
expect_fail "desktop -s nonexistent" "$SHALEC_BIN" desktop -s nonexistent
EXPECT_FAIL_CONTAINS="is not empty, cannot remove"
expect_fail "desktop -r" "$SHALEC_BIN" desktop -r
