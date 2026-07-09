# monitor subject: focus/desktop-ring mutation/rename/scale/pos for the
# current single-monitor model, plus remaining Phase 5 deferred-error rows.

"$SHALEC_BIN" monitor -a web chat || fail "monitor -a web chat failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "phase3
web
chat" ] || fail "query -D after monitor -a expected phase3/web/chat, got '$out'"
"$SHALEC_BIN" desktop -f web || fail "desktop -f web after monitor -a failed"
out=$("$SHALEC_BIN" query -T)
[ "$out" = "null" ] || fail "query -T on empty focused desktop web expected null, got '$out'"
"$SHALEC_BIN" desktop -r || fail "desktop -r on empty focused desktop web failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "phase3
chat" ] || fail "query -D after removing web expected phase3/chat, got '$out'"
"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 restore failed"

EXPECT_FAIL_CONTAINS="reordering desktops requires"
expect_fail "monitor -o" "$SHALEC_BIN" monitor -o web
EXPECT_FAIL_CONTAINS="monitor swap requires"
expect_fail "monitor -s" "$SHALEC_BIN" monitor -s focused

"$SHALEC_BIN" monitor -f focused || fail "monitor -f focused failed"

"$SHALEC_BIN" monitor -d phase3-mon || fail "monitor -d phase3-mon failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "phase3-mon" ] || fail "query -D after monitor -d expected 'phase3-mon', got '$out'"
"$SHALEC_BIN" monitor -d phase3 || fail "monitor -d phase3 (restore) failed"

"$SHALEC_BIN" monitor -n mon0 || fail "monitor -n mon0 failed"
out=$("$SHALEC_BIN" query -M)
[ "$out" = "mon0" ] || fail "query -M after monitor -n expected 'mon0', got '$out'"

"$SHALEC_BIN" monitor --scale 2 || fail "monitor --scale 2 failed"
"$SHALEC_BIN" monitor --pos 0,0 || fail "monitor --pos 0,0 failed"
