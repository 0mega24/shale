#!/bin/sh
set -u

# Scripted manual-QA sequence for test/tty_smoke.sh --demo: opens a few
# tiled windows, drives a presel split so the retile/overlay feedback is
# visible on the real renderer, then exercises the scratchpad. Meant to be
# eyeballed on real DRM hardware, not asserted against automatically.

SHALEC=${SHALEC_BIN:-./build/shalec/shalec}
TERM_CMD=${TERM_CMD:-"env -u DISPLAY WINIT_UNIX_BACKEND=wayland alacritty"}

wait_for_node_count() {
	target=$1
	i=0
	while [ "$("$SHALEC" query -N 2>/dev/null | wc -l)" -lt "$target" ]; do
		i=$((i + 1))
		if [ "$i" -gt 100 ]; then
			echo "tty_smoke_demo: timed out waiting for $target tiled window(s)" >&2
			return 1
		fi
		sleep 0.1
	done
}

echo "tty_smoke_demo: opening 3 tiled windows"
for n in 1 2 3; do
	sh -c "$TERM_CMD" &
	wait_for_node_count "$n" || exit 1
done

echo "tty_smoke_demo: preselecting south on the focused node (retile should be visible live)"
"$SHALEC" node -i south
"$SHALEC" node -o 0.5

echo "tty_smoke_demo: exercising the scratchpad (spawn, hide, reshow)"
"$SHALEC" scratchpad toggle
sleep 1
"$SHALEC" scratchpad hide
sleep 1
"$SHALEC" scratchpad toggle

echo "tty_smoke_demo: sequence complete; presel overlay and scratchpad are left visible for inspection"
