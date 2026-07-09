# desktop subject: focus/activate/rename/reset for the current
# single-desktop model, plus the Phase 5 deferred-error rows.

"$SHALEC_BIN" desktop -f focused || fail "desktop -f focused failed"
"$SHALEC_BIN" desktop -a focused || fail "desktop -a focused failed"
"$SHALEC_BIN" desktop -n phase3 || fail "desktop -n phase3 failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "phase3" ] || fail "query -D after desktop rename expected 'phase3', got '$out'"
"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 failed"
"$SHALEC_BIN" desktop -a phase3 || fail "desktop -a phase3 failed"

"$SHALEC_BIN" desktop -R || fail "desktop -R on empty desktop failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"client":null'*) ;;
	*) fail "query -T after desktop -R expected an empty receptacle leaf, got '$out'" ;;
esac

EXPECT_FAIL_CONTAINS="moving desktops between monitors requires"
expect_fail "desktop -m focused" "$SHALEC_BIN" desktop -m focused
EXPECT_FAIL_CONTAINS="desktop swap requires"
expect_fail "desktop -s focused" "$SHALEC_BIN" desktop -s focused
EXPECT_FAIL_CONTAINS="desktop removal requires"
expect_fail "desktop -r" "$SHALEC_BIN" desktop -r
EXPECT_FAIL_CONTAINS="void spaces require Phase 5"
expect_fail "desktop --add-void" "$SHALEC_BIN" desktop --add-void focused
