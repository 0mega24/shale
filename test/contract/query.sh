# query subject: read-only introspection with no windows mapped yet.

out=$("$SHALEC_BIN" query -T)
[ "$out" = "null" ] || fail "query -T with no windows expected 'null', got '$out'"

out=$("$SHALEC_BIN" query -D)
[ "$out" = "Desktop" ] || fail "query -D expected default desktop 'Desktop', got '$out'"

out=$("$SHALEC_BIN" query -M)
[ "$out" = "Monitor" ] || fail "query -M expected default monitor 'Monitor', got '$out'"

out=$("$SHALEC_BIN" query -H)
case "$out" in
	"[]"*) ;;
	*) fail "query -H expected JSON array, got '$out'" ;;
esac

out=$("$SHALEC_BIN" query -S)
case "$out" in
	"[]"*) ;;
	*) fail "query -S expected JSON array, got '$out'" ;;
esac

out=$("$SHALEC_BIN" query --effects)
[ "$out" = "[]" ] || fail "query --effects expected Phase 6 placeholder [], got '$out'"

# Selector-scope combinations: -m/-d/-n only validate the selector against
# the current single-monitor/single-desktop model (see docs/phase-audit.md),
# they don't actually narrow -N/-D/-M output yet, so what's real to assert
# here is that scope resolution succeeds/fails correctly and combines.
"$SHALEC_BIN" query -m focused -N >/dev/null || fail "query -m focused -N failed"
"$SHALEC_BIN" query -d focused -D >/dev/null || fail "query -d focused -D failed"
"$SHALEC_BIN" query -m focused -d focused -D >/dev/null \
	|| fail "query -m focused -d focused -D (combined scope) failed"

EXPECT_FAIL_CONTAINS="no such monitor"
expect_fail "query -m <bogus> -N" "$SHALEC_BIN" query -m nosuchmon -N
EXPECT_FAIL_CONTAINS="no such desktop"
expect_fail "query -d <bogus> -D" "$SHALEC_BIN" query -d nosuchdesk -D
EXPECT_FAIL_CONTAINS="no such node"
expect_fail "query -n focused -T (no nodes mapped yet)" "$SHALEC_BIN" query -n focused -T
