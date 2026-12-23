# shale-fve.9: 'monitor -f' moves keyboard focus with the focused monitor: to a window there, also
# one that never had focus or a floating one, and to no window when the monitor is empty. An open
# Overview keeps the keyboard focus on an empty monitor.
add_monitor
fms_base=$("$SHALEC_BIN" query -M | head -n1)
fms_side=$("$SHALEC_BIN" query -M | tail -n1)
fms_switch() { # fms_switch <monitor> <app_id|none>
	"$SHALEC_BIN" monitor -f "$1" || fail "focus_monitor_switch: monitor -f $1 failed"
	[ "$("$SHALEC_BIN" query -M -m focused)" = "$1" ] ||
		fail "focus_monitor_switch: $1 is not the focused monitor"
	fms_out=$(keyboard_on "$2" 2>&1) || fail "focus_monitor_switch: $1: $fms_out"
}
"$SHALEC_BIN" monitor -f "$fms_base" || fail "focus_monitor_switch: monitor -f $fms_base failed"
SHALE_HEADLESS_APP_ID=SwitchA "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"

fms_switch "$fms_side" none
fms_switch "$fms_base" SwitchA

"$SHALEC_BIN" rule -a SwitchF monitor="$fms_side" state=floating ||
	fail "focus_monitor_switch: rule -a failed"
SHALE_HEADLESS_APP_ID=SwitchF "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
CLIENT_PID2=$!
wait_for_mapped_client "$CLIENT_LOG2"
keyboard_on SwitchA || fail "focus_monitor_switch: SwitchF took focus from the other monitor"
fms_switch "$fms_side" SwitchF
fms_switch "$fms_base" SwitchA

# The remembered floating window wins over the tiled one.
"$SHALEC_BIN" monitor -f "$fms_side" || fail "focus_monitor_switch: monitor -f $fms_side failed"
SHALE_HEADLESS_APP_ID=SwitchT "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
CLIENT_PID3=$!
wait_for_mapped_client "$CLIENT_LOG3"
fms_switch "$fms_base" SwitchA
fms_switch "$fms_side" SwitchT
fms_id=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print(next(w["id"] for w in json.load(sys.stdin) if w["app_id"] == "SwitchF"))')
"$SHALEC_BIN" node "$fms_id" -f || fail "focus_monitor_switch: node -f on SwitchF failed"
fms_switch "$fms_base" SwitchA
fms_switch "$fms_side" SwitchF

kill "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
CLIENT_PID3=""
CLIENT_PID2=""
fms_only_a() {
	[ "$("$SHALEC_BIN" query --windows | grep -o '"app_id"' | wc -l)" -eq 1 ]
}
wait_until "focus_monitor_switch: side windows remained" 5 fms_only_a
fms_switch "$fms_base" SwitchA
"$SHALEC_BIN" overview open || fail "focus_monitor_switch: overview open failed"
fms_switch "$fms_side" SwitchA
"$SHALEC_BIN" overview close || fail "focus_monitor_switch: overview close failed"

# shale-lg0: the focused desktop is swapped with a hidden one, or moves to a monitor that does not
# show it: its window loses the keyboard.
fms_switch "$fms_base" SwitchA
fms_desk=$("$SHALEC_BIN" query -D -d focused)
"$SHALEC_BIN" monitor "$fms_base" -a fms-other || fail "focus_monitor_switch: monitor -a failed"
"$SHALEC_BIN" desktop "$fms_desk" -s fms-other || fail "focus_monitor_switch: desktop -s failed"
fms_out=$(keyboard_on none 2>&1) || fail "focus_monitor_switch: desktop -s, hidden: $fms_out"
"$SHALEC_BIN" desktop fms-other -s "$fms_desk" || fail "focus_monitor_switch: desktop -s failed"
fms_out=$(keyboard_on SwitchA 2>&1) || fail "focus_monitor_switch: desktop -s, shown: $fms_out"
# With another name than the desktop that comes: two of one name are one workspace, side by side.
"$SHALEC_BIN" monitor "$fms_side" -d fms-side || fail "focus_monitor_switch: monitor -d failed"
"$SHALEC_BIN" desktop "$fms_desk" -m "$fms_side" || fail "focus_monitor_switch: desktop -m failed"
fms_out=$(keyboard_on none 2>&1) || fail "focus_monitor_switch: desktop -m, hidden: $fms_out"

kill "$CLIENT_PID" 2>/dev/null
CLIENT_PID=""
