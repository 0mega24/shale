# shale-fve.4: closing the focused, last tiled window must hand keyboard focus to the floating
# window that stays on the desktop.

SHALE_HEADLESS_APP_ID=FocusCloseA "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG" 10 || cat "$SHALE_LOG" >&2
SHALE_HEADLESS_APP_ID=FocusCloseF "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
CLIENT_PID2=$!
wait_for_mapped_client "$CLIENT_LOG2" 10 || cat "$SHALE_LOG" >&2
wait_until "focus_close_history: expected two mapped nodes" 5 windowed_count_is 2

ids=$(window_ids_of "$("$SHALEC_BIN" query -T)")
id_a=$(printf '%s\n' "$ids" | sed -n '1p')
id_f=$(printf '%s\n' "$ids" | sed -n '2p')
"$SHALEC_BIN" node "$id_f" -t floating || fail "focus_close_history: node -t floating failed"
"$SHALEC_BIN" node "$id_a" -f || fail "focus_close_history: node -f on the tiled window failed"
"$SHALEC_BIN" node "$id_a" -c || fail "focus_close_history: node -c on the tiled window failed"
wait_until "focus_close_history: $id_a remained after node -c" 5 node_gone "$id_a"
"$SHALEC_BIN" query --windows | grep -q "\"id\":\"$id_f\"[^}]*\"focused\":true" ||
	fail "focus_close_history: floating $id_f has no keyboard focus after the tiled window closed"

kill "$CLIENT_PID" "$CLIENT_PID2" 2>/dev/null
CLIENT_PID2=""
CLIENT_PID=""
