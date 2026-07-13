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
case "$out" in
	*'"name":"scene"'*'"renderer":"pixman"'*'"software":true'*'"frames":'*'"commits":'*'"failures":'*'"timer_samples":'*'"last_render_ns":'*'"avg_render_ns":'*'"last_buffers":'*'"avg_buffers":'*'"max_buffers":'*'"name":"opacity"'*'"runs":'*'"skips":'*'"dirty":'*'"clean":'*'"name":"corner"'*'"runs":'*'"skips":'*'"dirty":'*'"clean":'*'"name":"blur"'*'"runs":'*'"skips":'*'"dirty":'*'"clean":'*) ;;
	*) fail "query --effects expected scene render instrumentation, got '$out'" ;;
esac

# Selector-scope combinations narrow output when the selected scope exists.
out=$("$SHALEC_BIN" query -m focused -D)
[ "$out" = "Desktop" ] || fail "query -m focused -D expected Desktop, got '$out'"
out=$("$SHALEC_BIN" query -d focused -D)
[ "$out" = "Desktop" ] || fail "query -d focused -D expected Desktop, got '$out'"
out=$("$SHALEC_BIN" query -m focused -d focused -D)
[ "$out" = "Desktop" ] || fail "query -m focused -d focused -D expected Desktop, got '$out'"
out=$("$SHALEC_BIN" query -m focused -M)
[ "$out" = "Monitor" ] || fail "query -m focused -M expected Monitor, got '$out'"

EXPECT_FAIL_CONTAINS="no such monitor"
expect_fail "query -m <bogus> -N" "$SHALEC_BIN" query -m nosuchmon -N
EXPECT_FAIL_CONTAINS="no such desktop"
expect_fail "query -d <bogus> -D" "$SHALEC_BIN" query -d nosuchdesk -D
EXPECT_FAIL_CONTAINS="no such node"
expect_fail "query -n focused -T (no nodes mapped yet)" "$SHALEC_BIN" query -n focused -T
