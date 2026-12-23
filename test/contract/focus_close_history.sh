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

# shale-fve.3, shale-fve.8: a closing window hands focus to the most recent window, tiled or
# floating, not to the sibling leaf. A row is "<floating windows>:<focus order>:<next focus>";
# the last window of the focus order closes.
focused_is() {
	[ "$("$SHALEC_BIN" query -N -n focused)" = "$1" ]
}
for fch_row in ":c a:c" "b:a b c:b" "b:b a c:a" "b c:a b c:b"; do
	fch_order=${fch_row#*:}
	fch_want=${fch_order#*:}
	fch_order=${fch_order%:*}
	wait_until "focus_close_history: windows remained before '$fch_row'" 5 windowed_count_is 0
	SHALE_HEADLESS_APP_ID=FocusHistA "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG" 10 || cat "$SHALE_LOG" >&2
	wait_until "focus_close_history: A was not mapped" 5 windowed_count_is 1
	id_a=$("$SHALEC_BIN" query -N -n focused)
	SHALE_HEADLESS_APP_ID=FocusHistB "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2" 10 || cat "$SHALE_LOG" >&2
	wait_until "focus_close_history: B was not mapped" 5 windowed_count_is 2
	id_b=$("$SHALEC_BIN" query -N -n focused)
	SHALE_HEADLESS_APP_ID=FocusHistC "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
	CLIENT_PID3=$!
	wait_for_mapped_client "$CLIENT_LOG3" 10 || cat "$SHALE_LOG" >&2
	wait_until "focus_close_history: C was not mapped" 5 windowed_count_is 3
	id_c=$("$SHALEC_BIN" query -N -n focused)
	[ "$id_a" != "$id_b" ] && [ "$id_b" != "$id_c" ] && [ "$id_a" != "$id_c" ] ||
		fail "focus_close_history: new windows did not take focus ($id_a $id_b $id_c)"

	for fch_w in ${fch_row%%:*}; do
		eval "fch_id=\$id_$fch_w"
		"$SHALEC_BIN" node "$fch_id" -t floating || fail "focus_close_history: float $fch_w failed"
	done
	for fch_w in $fch_order; do
		eval "fch_id=\$id_$fch_w"
		"$SHALEC_BIN" node "$fch_id" -f || fail "focus_close_history: node -f on $fch_w failed"
	done
	"$SHALEC_BIN" node "$fch_id" -c || fail "focus_close_history: node -c on $fch_w failed"
	wait_until "focus_close_history: $fch_id remained after node -c" 5 node_gone "$fch_id"
	eval "fch_id=\$id_$fch_want"
	focused_is "$fch_id" ||
		fail "focus_close_history: '$fch_row' focused $("$SHALEC_BIN" query -N -n focused), not $fch_id"
	"$SHALEC_BIN" query --windows | grep -q "\"id\":\"$fch_id\"[^}]*\"focused\":true" ||
		fail "focus_close_history: '$fch_row': $fch_id has no keyboard focus"

	kill "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID3=""
	CLIENT_PID2=""
	CLIENT_PID=""
done

# shale-1h2: a desktop keeps its own focus order when it moves. A, B and C are on "moves" and
# have focus in the order B, A, C; D is on another desktop and has focus after them.
add_monitor
fch_name=$("$SHALEC_BIN" query -M | head -n1)
fch_side=$("$SHALEC_BIN" query -M | tail -n1)
fch_newest() { # fch_newest: the window of the history that has focus on the shown desktop
	"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print(*[w["app_id"][-1] for w in json.load(sys.stdin) if w["focused"]])'
}
fch_replug() {
	remove_monitor
	add_monitor
}
for fch_row in "$SHALEC_BIN desktop moves -m $fch_name" "$SHALEC_BIN desktop moves -s other" \
	"$SHALEC_BIN monitor $fch_name -s $fch_side" "remove_monitor" "fch_replug"; do
	wait_until "focus_close_history: windows remained before '$fch_row'" 5 windowed_count_is 0
	[ "$("$SHALEC_BIN" query -M | wc -l)" = 2 ] || add_monitor
	"$SHALEC_BIN" monitor "$fch_name" -d other || fail "focus_close_history: -d other failed"
	"$SHALEC_BIN" monitor "$fch_side" -d moves rest || fail "focus_close_history: -d moves failed"
	fch_pids=""
	for fch_w in A B C D; do
		fch_desk=moves
		[ "$fch_w" != D ] || fch_desk=other
		"$SHALEC_BIN" desktop -f "$fch_desk" || fail "focus_close_history: show $fch_desk failed"
		SHALE_HEADLESS_APP_ID=FocusMove$fch_w "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
		fch_pids="$fch_pids $!"
		wait_for_mapped_client "$CLIENT_LOG" 10 || cat "$SHALE_LOG" >&2
		eval "id_$fch_w=\$(\"\$SHALEC_BIN\" query -N -n focused)"
	done
	"$SHALEC_BIN" node "$id_B" -t floating || fail "focus_close_history: float B failed"
	for fch_id in "$id_B" "$id_A" "$id_C" "$id_D"; do
		"$SHALEC_BIN" node "$fch_id" -f || fail "focus_close_history: node -f $fch_id failed"
	done
	# shellcheck disable=SC2086
	$fch_row || fail "focus_close_history: '$fch_row' failed"
	fch_desk=moves
	case "$fch_row" in *" -s other") fch_desk=other ;; esac # the windows are there now
	"$SHALEC_BIN" desktop -f "$fch_desk" || fail "focus_close_history: show $fch_desk after '$fch_row' failed"
	for fch_w in C A B; do
		[ "$(fch_newest)" = "$fch_w" ] ||
			fail "focus_close_history: '$fch_row': '$(fch_newest)' has focus, not $fch_w"
		eval "fch_id=\$id_$fch_w"
		"$SHALEC_BIN" node "$fch_id" -c || fail "focus_close_history: close $fch_w failed"
		wait_until "focus_close_history: $fch_w remained" 5 node_gone "$fch_id"
	done
	# shellcheck disable=SC2086
	kill $fch_pids 2>/dev/null
done
