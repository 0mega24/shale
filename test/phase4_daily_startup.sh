#!/bin/sh
set -eu

ROOT=${SHALE_ROOT:-$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)}
SHALEC=${SHALEC_BIN:-"$ROOT/build/shalec/shalec"}
HKD=${SHALE_HKD_BIN:-"$ROOT/build/shale-hkd/shale-hkd"}
TERM_CMD=${TERM_CMD:-"env -u DISPLAY WINIT_UNIX_BACKEND=wayland alacritty"}

wait_for_ipc() {
	i=0
	while [ ! -S "$XDG_RUNTIME_DIR/shale-socket" ]; do
		i=$((i + 1))
		if [ "$i" -gt 100 ]; then
			echo "phase4_daily_startup: timed out waiting for $XDG_RUNTIME_DIR/shale-socket" >&2
			exit 1
		fi
		sleep 0.1
	done
}

run() {
	"$SHALEC" "$@"
}

wait_for_ipc

run config border_width 2
run config focused_border_color "#808080"
run config normal_border_color "#505050"
run config presel_feedback_color "#808080"
run config window_gap 4
run config split_ratio 0.5
run config borderless_monocle true
run config gapless_monocle true
run config scratch.width_ratio 0.75
run config scratch.height_ratio 0.75
run config scratchpad.spawn_command 'setsid alacritty --class shale-scratch'
run config scratchpad.default ""
run wm --bind super+alt+Return -- sh -c 'bspc scratchpad toggle'

"$HKD" &
HKD_PID=$!

i=0
while ! run wm --binds 2>/tmp/shale-phase4-binds.err | grep -q 'super+Return --'; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		echo "phase4_daily_startup: shale-hkd did not register super+Return" >&2
		cat /tmp/shale-phase4-binds.err >&2
		break
	fi
	kill -0 "$HKD_PID" 2>/dev/null || {
		echo "phase4_daily_startup: shale-hkd exited before registering bindings" >&2
		break
	}
	sleep 0.1
done
run wm --binds >/tmp/shale-phase4-binds 2>/tmp/shale-phase4-binds.err || true

sh -c "$TERM_CMD" &

wait
