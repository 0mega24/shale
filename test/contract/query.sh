# query subject: read-only introspection with no windows mapped yet.

out=$("$SHALEC_BIN" query -T)
[ "$out" = "null" ] || fail "query -T with no windows expected 'null', got '$out'"

out=$("$SHALEC_BIN" query -D)
[ "$out" = "0" ] || fail "query -D expected default desktop '0', got '$out'"

out=$("$SHALEC_BIN" query -M)
[ "$out" = "0" ] || fail "query -M expected default monitor '0', got '$out'"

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
