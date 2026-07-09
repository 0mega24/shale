#!/bin/sh
set -eu

ROOT=${SHALE_ROOT:-$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)}
SHALEC=${SHALEC_BIN:-"$ROOT/build/shalec/shalec"}
HKD=${SHALE_HKD_BIN:-"$ROOT/build/shale-hkd/shale-hkd"}
TERM_CMD=${TERM_CMD:-"env -u DISPLAY WINIT_UNIX_BACKEND=wayland alacritty"}

run() {
	"$SHALEC" "$@"
}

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
run config scratchpad.spawn_command 'setsid alacritty --class Alacritty,scratchterm'
run config scratchpad.default scratchterm

"$HKD" &

sh -c "$TERM_CMD" &

wait
