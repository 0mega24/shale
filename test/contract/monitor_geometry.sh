# monitor_geometry: one event for each monitor whose rectangle, content_rectangle, scale or
# transform changed, none when nothing changed. The commands run in order and the events are
# compared once at the end, so an extra event also fails.

mg_ids() {
	"$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
print(" ".join(m["id"] for m in json.load(sys.stdin)))'
}

mg_expected=""
# mg_expect <id> <x y w h of rectangle> <x y w h of content_rectangle>
mg_expect() {
	mg_expected="$mg_expected$(printf '{"event":"monitor_geometry","monitor":"%s","rectangle":{"x":%d,"y":%d,"width":%d,"height":%d},"content_rectangle":{"x":%d,"y":%d,"width":%d,"height":%d}}' "$@")
"
}

mg_run() {
	"$SHALEC_BIN" "$@" || fail "monitor_geometry: shalec $* failed"
}

mg_reload() {
	mkdir -p "$XDG_CONFIG_HOME/shale"
	printf '%s\n' "$1" >"$XDG_CONFIG_HOME/shale/init.lua"
	kill -USR1 "$SHALE_PID" || fail "monitor_geometry: SIGUSR1 failed"
	"$SHALEC_BIN" query -M >/dev/null || fail "monitor_geometry: no answer after a reload"
}

mg_a=$(mg_ids)
"$SHALEC_BIN" subscribe monitor_geometry --json >"$SUB_OUT" 2>&1 &
SUB_PID=$!
subscribe_ready "$SUB_PID"

mg_run monitor --mode 640x480
mg_expect "$mg_a" 0 0 640 480 0 0 640 480
mg_run monitor --mode 640x480
mg_run monitor --scale 2 --transform 90
mg_expect "$mg_a" 0 0 240 320 0 0 240 320
# The logical size stays the same: only the scale and the mode change.
mg_run monitor --mode 1280x960 --scale 4
mg_expect "$mg_a" 0 0 240 320 0 0 240 320
mg_run monitor --mode 1280x720 --scale 1 --transform normal
mg_expect "$mg_a" 0 0 1280 720 0 0 1280 720

mg_run config underscan.top 17
mg_expect "$mg_a" 0 0 1280 720 0 17 1280 703
mg_run config underscan.top 17
mg_run config border_width 5
mg_run config underscan.top 0
mg_expect "$mg_a" 0 0 1280 720 0 0 1280 720

# A new monitor sends its first geometry. Its automatic place follows the monitor on its left.
add_monitor
mg_b=$(mg_ids | cut -d' ' -f2)
mg_expect "$mg_b" 1280 0 1280 720 1280 0 1280 720
mg_run monitor HEADLESS-1 --mode 640x480
mg_expect "$mg_a" 0 0 640 480 0 0 640 480
mg_expect "$mg_b" 640 0 1280 720 640 0 1280 720

mg_config='monitor("unknown:unknown:HEADLESS-1", {pos = {0, 0}, scale = 2})
config_for("unknown:unknown:HEADLESS-1", "underscan.left", 20)'
mg_reload "$mg_config"
mg_expect "$mg_a" 0 0 320 240 20 0 300 240
mg_expect "$mg_b" 320 0 1280 720 320 0 1280 720
mg_reload "$mg_config"

mg_run monitor HEADLESS-2 --pos 320,100
mg_expect "$mg_b" 320 100 1280 720 320 100 1280 720

mg_got_all() {
	[ "$(wc -l <"$SUB_OUT")" -ge "$(printf '%s' "$mg_expected" | wc -l)" ]
}
wait_until "monitor_geometry: events are missing" 5 mg_got_all
[ "$(cat "$SUB_OUT")
" = "$mg_expected" ] || fail "monitor_geometry: expected
$mg_expected
got
$(cat "$SUB_OUT")"
kill "$SUB_PID" 2>/dev/null
SUB_PID=""
remove_monitor
