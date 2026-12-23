# cursor subject: cursor.theme and cursor.size reach the xcursor manager and the environment of
# later children. Own family: the scratchpad spawn stays pending and would claim later windows.
out=$("$SHALEC_BIN" config cursor.size)
[ "$out" = "24" ] || fail "config cursor.size default expected '24', got '$out'"
EXPECT_FAIL_CONTAINS="" expect_fail "config cursor.size 7" "$SHALEC_BIN" config cursor.size 7
"$SHALEC_BIN" config cursor.theme Adwaita || fail "config cursor.theme Adwaita failed"
"$SHALEC_BIN" config cursor.size 48 || fail "config cursor.size 48 failed"
out=$("$SHALEC_BIN" config cursor.size)
[ "$out" = "48" ] || fail "config cursor.size after set expected '48', got '$out'"
cursor_env="$XDG_RUNTIME_DIR/cursor-env"
"$SHALEC_BIN" config scratchpad.profile_cursorenv \
	"echo \"\${XCURSOR_THEME:-} \${XCURSOR_SIZE:-}\" >'$cursor_env'" ||
	fail "set scratchpad.profile_cursorenv failed"
"$SHALEC_BIN" scratchpad toggle cursorenv || fail "scratchpad toggle cursorenv failed"
wait_until "spawned program wrote no cursor env" 5 grep -q . "$cursor_env"
grep -qx "Adwaita 48" "$cursor_env" || fail "spawned program saw cursor env: $(cat "$cursor_env")"
"$SHALEC_BIN" config cursor.theme "" || fail "config cursor.theme restore failed"
"$SHALEC_BIN" config cursor.size 24 || fail "config cursor.size restore failed"
