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

# shale-xny: subscribe_ready also waits for a subscriber that is slow between socket() and connect().
>"$SUB_OUT"
python3 -c '
import os, socket, sys, time
s = socket.socket(socket.AF_UNIX)
time.sleep(1)
s.connect(sys.argv[1])
request = b"subscribe\0desktop_layout\0"
os.write(s.fileno(), len(request).to_bytes(4, "little") + request)
while data := s.recv(4096):
    os.write(1, data)
' "$SOCKET" >"$SUB_OUT" 2>&1 &
SUB_PID=$!
subscribe_ready "$SUB_PID"
"$SHALEC_BIN" desktop -l monocle || fail "desktop -l monocle for a slow subscriber failed"
wait_until "a slow subscriber missed its first event" 3 grep -aq desktop_layout "$SUB_OUT"
kill "$SUB_PID" 2>/dev/null
SUB_PID=""
"$SHALEC_BIN" desktop -l tiled || fail "desktop -l tiled (restore after slow) failed"

# shale-y9w.16: a floating window that closes reports its own desktop, not the focused one.
add_monitor
"$SHALEC_BIN" monitor -f HEADLESS-2 || fail "node_remove floating: monitor -f HEADLESS-2 failed"
>"$SUB_OUT"
"$SHALEC_BIN" subscribe node_add node_remove >"$SUB_OUT" 2>&1 &
SUB_PID=$!
subscribe_ready "$SUB_PID"
SHALE_HEADLESS_APP_ID=NodeRemoveFloat "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG" 10 || cat "$SHALE_LOG" >&2
wait_until "subscribe never saw node_add on HEADLESS-2" 5 grep -q '^node_add ' "$SUB_OUT"
add_desk=$(awk '/^node_add /{print $3; exit}' "$SUB_OUT")
float_id=$("$SHALEC_BIN" query -N -n focused)
"$SHALEC_BIN" node "$float_id" -t floating || fail "node -t floating for node_remove case failed"
"$SHALEC_BIN" monitor -f HEADLESS-1 || fail "node_remove floating: monitor -f HEADLESS-1 failed"
"$SHALEC_BIN" node "$float_id" -c || fail "node -c on floating window on HEADLESS-2 failed"
wait_until "subscribe never saw node_remove for the floating window" 5 grep -q '^node_remove ' "$SUB_OUT"
remove_desk=$(awk '/^node_remove /{print $3; exit}' "$SUB_OUT")
[ "$remove_desk" = "$add_desk" ] ||
	fail "node_remove reported desktop $remove_desk, expected the window's desktop $add_desk"
kill "$SUB_PID" 2>/dev/null
wait "$SUB_PID" 2>/dev/null || true
SUB_PID=""
kill "$CLIENT_PID" 2>/dev/null
CLIENT_PID=""
