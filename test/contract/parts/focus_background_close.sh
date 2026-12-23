# shale-fve.2: a window that closes on a monitor without keyboard focus must not take focus.
# The subspace there remembers the next window as its focus.

add_monitor
first_monitor=$("$SHALEC_BIN" query -M -m focused)
SHALE_HEADLESS_APP_ID=BgCloseA "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG" 10 || cat "$SHALE_LOG" >&2
"$SHALEC_BIN" monitor -f HEADLESS-2 || fail "focus_background_close: monitor -f HEADLESS-2 failed"
SHALE_HEADLESS_APP_ID=BgCloseB "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
CLIENT_PID2=$!
wait_for_mapped_client "$CLIENT_LOG2" 10 || cat "$SHALE_LOG" >&2
SHALE_HEADLESS_APP_ID=BgCloseC "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
CLIENT_PID3=$!
wait_for_mapped_client "$CLIENT_LOG3" 10 || cat "$SHALE_LOG" >&2

window_id_of() {
	"$SHALEC_BIN" query --windows | APP="$1" python3 -c '
import json, os, sys
print(next(w["id"] for w in json.load(sys.stdin) if w["app_id"] == os.environ["APP"]))
'
}
window_focused() {
	"$SHALEC_BIN" query --windows | grep -q "\"id\":\"$1\"[^}]*\"focused\":true"
}
id_a=$(window_id_of BgCloseA)
id_b=$(window_id_of BgCloseB)
id_c=$(window_id_of BgCloseC)
"$SHALEC_BIN" node "$id_a" -f || fail "focus_background_close: node -f on A failed"
kill "$CLIENT_PID3"
CLIENT_PID3=""
wait_until "focus_background_close: $id_c remained after its client died" 5 node_gone "$id_c"
window_focused "$id_a" || fail "focus_background_close: A lost keyboard focus to a background close"
[ "$("$SHALEC_BIN" query -M -m focused)" = "$first_monitor" ] ||
	fail "focus_background_close: the focused monitor moved off $first_monitor"
"$SHALEC_BIN" monitor -f HEADLESS-2 || fail "focus_background_close: monitor -f HEADLESS-2 failed"
window_focused "$id_b" || fail "focus_background_close: HEADLESS-2 did not remember B as its focus"

kill "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
CLIENT_PID2=""
CLIENT_PID=""
