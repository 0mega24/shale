#!/bin/sh
set -eu

ROOT=${SHALE_ROOT:-$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)}
SHALEC=${SHALEC_BIN:-"$ROOT/build/shalec/shalec"}
HKD=${SHALE_HKD_BIN:-"$ROOT/build/shale-hkd/shale-hkd"}
TERM_CMD=${TERM_CMD:-"env -u DISPLAY WINIT_UNIX_BACKEND=wayland alacritty"}
WORKSPACES=${SHALE_WORKSPACES:-"1 2 3 4 5 6 7 8 9 0"}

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

run monitor focused -d $WORKSPACES

run config border_width 10
run config focused_border_color "#808080"
run config normal_border_color "#505050"
run config presel_feedback_color "#808080"
run config window_gap 10
run config corner.radius 32
run config corner.sdf.enabled true
run config corner.mask_color "#00000000"
run config animation.window_open 400
run config animation.window_close 400
run config animation.move 200
run config animation.resize 200
run config animation.workspace 0
run config split_ratio 0.5
run config borderless_monocle true
run config gapless_monocle true
run config scratch.width_ratio 0.75
run config scratch.height_ratio 0.75
run config scratchpad.spawn_command 'setsid alacritty --class shale-scratch'
run config scratchpad.default ""
run config scratchpad.profile_term 'setsid alacritty --class shale-scratch-term --title scratch-term'
run config scratchpad.profile_notes 'setsid alacritty --class shale-scratch-notes --title scratch-notes'
run rule -a shale-scratch state=scratch
run rule -a shale-scratch-term state=scratch
run rule -a shale-scratch-notes state=scratch
run wm --bind super+alt+Return -- sh -c 'bspc scratchpad toggle'
run wm --bind super+alt+t -- sh -c 'bspc scratchpad toggle term'
run wm --bind super+alt+n -- sh -c 'bspc scratchpad toggle notes'
run wm --bind super+alt+space -- sh -c 'bspc scratchpad toggle last'
run wm --bind super+alt+BackSpace -- sh -c 'bspc scratchpad hide'

for workspace in $WORKSPACES; do
	key=$workspace
	[ "$workspace" = "0" ] && key=0
	run wm --bind "super+$key" -- sh -c "bspc workspace -f '$workspace'"
	run wm --bind "super+shift+$key" -- sh -c "bspc node -d '$workspace'"
done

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
