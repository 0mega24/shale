# config subject: runtime settings get/set, and the Phase 5 scoped-config
# deferred error.

out=$("$SHALEC_BIN" config border_width)
[ "$out" = "2" ] || fail "config border_width default expected '2', got '$out'"

"$SHALEC_BIN" config border_width 7 || fail "config border_width 7 failed"
out=$("$SHALEC_BIN" config border_width)
[ "$out" = "7" ] || fail "config border_width after set expected '7', got '$out'"

EXPECT_FAIL_CONTAINS="scoped config requires"
expect_fail "scoped config get" "$SHALEC_BIN" config -m focused border_width
expect_fail "scoped config set" "$SHALEC_BIN" config -m focused border_width 9
