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

out=$("$SHALEC_BIN" config bindings.repeat_delay_ms)
[ "$out" = "600" ] || fail "config bindings.repeat_delay_ms default expected '600', got '$out'"
"$SHALEC_BIN" config bindings.repeat_delay_ms 300 || fail "config bindings.repeat_delay_ms 300 failed"
out=$("$SHALEC_BIN" config bindings.repeat_interval_ms)
[ "$out" = "40" ] || fail "config bindings.repeat_interval_ms default expected '40', got '$out'"
"$SHALEC_BIN" config bindings.repeat_interval_ms 50 || fail "config bindings.repeat_interval_ms 50 failed"
out=$("$SHALEC_BIN" config layout.min_window_width)
[ "$out" = "80" ] || fail "config layout.min_window_width default expected '80', got '$out'"
"$SHALEC_BIN" config layout.min_window_width 120 || fail "config layout.min_window_width 120 failed"
out=$("$SHALEC_BIN" config layout.min_window_height)
[ "$out" = "60" ] || fail "config layout.min_window_height default expected '60', got '$out'"
"$SHALEC_BIN" config layout.min_window_height 90 || fail "config layout.min_window_height 90 failed"
out=$("$SHALEC_BIN" config session.vt_switching)
[ "$out" = "true" ] || fail "config session.vt_switching default expected 'true', got '$out'"
"$SHALEC_BIN" config session.vt_switching false || fail "config session.vt_switching false failed"
"$SHALEC_BIN" config bindings.repeat_delay_ms 600 || fail "config bindings.repeat_delay_ms restore failed"
"$SHALEC_BIN" config bindings.repeat_interval_ms 40 || fail "config bindings.repeat_interval_ms restore failed"
"$SHALEC_BIN" config layout.min_window_width 80 || fail "config layout.min_window_width restore failed"
"$SHALEC_BIN" config layout.min_window_height 60 || fail "config layout.min_window_height restore failed"
"$SHALEC_BIN" config session.vt_switching true || fail "config session.vt_switching restore failed"

EXPECT_FAIL_CONTAINS="scoped config requires"
expect_fail "scoped config get" "$SHALEC_BIN" config -m focused border_width
expect_fail "scoped config set" "$SHALEC_BIN" config -m focused border_width 9
