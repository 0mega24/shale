# subscribe subject: unknown event type, and terse/--json event delivery
# using desktop -l monocle/tiled as the triggering command.

EXPECT_FAIL_CONTAINS="unknown event type"
expect_fail "subscribe unknown event" "$SHALEC_BIN" subscribe not_an_event

"$SHALEC_BIN" subscribe desktop_layout --json >"$SUB_OUT" 2>&1 &
SUB_PID=$!
subscribe_ready "$SUB_PID"
"$SHALEC_BIN" desktop -l monocle || fail "desktop -l monocle failed"
wait_until "subscribe --json never saw a desktop_layout event" 5 grep -q '"event":"desktop_layout"' "$SUB_OUT"
if ! grep -q '"event":"desktop_layout"' "$SUB_OUT"; then
	fail "subscribe --json never saw a desktop_layout event"
	cat "$SUB_OUT" >&2
fi
if ! grep -q '"layout":"monocle"' "$SUB_OUT"; then
	fail "subscribe --json desktop_layout event missing layout=monocle"
fi
kill "$SUB_PID" 2>/dev/null
SUB_PID=""
"$SHALEC_BIN" desktop -l tiled || fail "desktop -l tiled (restore) failed"

>"$SUB_OUT"
"$SHALEC_BIN" subscribe desktop_layout >"$SUB_OUT" 2>&1 &
SUB_PID=$!
subscribe_ready "$SUB_PID"
"$SHALEC_BIN" desktop -l monocle || fail "desktop -l monocle for terse subscribe failed"
wait_until "subscribe terse never saw a desktop_layout event" 5 grep -q desktop_layout "$SUB_OUT"
if ! grep -q 'desktop_layout' "$SUB_OUT"; then
	fail "subscribe terse never saw a desktop_layout event"
	cat "$SUB_OUT" >&2
fi
kill "$SUB_PID" 2>/dev/null
SUB_PID=""
"$SHALEC_BIN" desktop -l tiled || fail "desktop -l tiled (restore after terse) failed"
