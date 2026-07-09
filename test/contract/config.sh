# config subject: runtime settings get/set, and the Phase 5 scoped-config
# deferred error.

out=$("$SHALEC_BIN" config border_width)
[ "$out" = "2" ] || fail "config border_width default expected '2', got '$out'"

"$SHALEC_BIN" config border_width 7 || fail "config border_width 7 failed"
out=$("$SHALEC_BIN" config border_width)
[ "$out" = "7" ] || fail "config border_width after set expected '7', got '$out'"

# Phase 4's hotkey chain timeout must be config-driven (CLAUDE.md's
# configurability mandate), not a hardcoded magic number in bindings.c.
out=$("$SHALEC_BIN" config bindings.chain_timeout_ms)
[ "$out" = "1000" ] || fail "config bindings.chain_timeout_ms default expected '1000', got '$out'"
"$SHALEC_BIN" config bindings.chain_timeout_ms 250 || fail "config bindings.chain_timeout_ms 250 failed"
out=$("$SHALEC_BIN" config bindings.chain_timeout_ms)
[ "$out" = "250" ] || fail "config bindings.chain_timeout_ms after set expected '250', got '$out'"
"$SHALEC_BIN" config bindings.chain_timeout_ms 1000 || fail "config bindings.chain_timeout_ms restore failed"

EXPECT_FAIL_CONTAINS="scoped config requires"
expect_fail "scoped config get" "$SHALEC_BIN" config -m focused border_width
expect_fail "scoped config set" "$SHALEC_BIN" config -m focused border_width 9
