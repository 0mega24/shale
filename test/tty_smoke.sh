#!/bin/sh
set -u

RENDERER=${WLR_RENDERER:-gles2}
STARTUP="env -u DISPLAY WINIT_UNIX_BACKEND=wayland alacritty"
BUILD_ONLY=0
RUN_TIMEOUT=120

usage() {
	cat <<EOF
usage: $0 [--pixman] [--demo] [--no-build] [--timeout SECONDS|--no-timeout] [--] [STARTUP_COMMAND...]

Launch shale from a real TTY using wlroots' DRM backend.
The run auto-exits after 120 seconds by default. Emergency quit bindings:
  Ctrl+Alt+BackSpace
  Ctrl+Alt+Escape

--demo replaces the startup command with test/tty_smoke_demo.sh, which opens
three tiled windows, presels a split (so the live retile/overlay is visible
on the real renderer), and exercises the scratchpad (spawn, hide, reshow),
then leaves everything up for visual inspection until the timeout.

Examples:
  $0
  $0 --pixman
  $0 --demo
  $0 --demo --timeout 60
  $0 --timeout 25
  $0 --no-timeout
  $0 -- foot
  $0 -- 'env -u DISPLAY WINIT_UNIX_BACKEND=wayland alacritty'

From another TTY or SSH session as the same user:
  export XDG_RUNTIME_DIR=/run/user/\$(id -u)
  ./build/shalec/shalec query -T
  ./build/shalec/shalec wm -g
  ./build/shalec/shalec wm -q
EOF
}

while [ "$#" -gt 0 ]; do
	case "$1" in
		--pixman)
			RENDERER=pixman
			shift
			;;
		--demo)
			STARTUP="sh ./test/tty_smoke_demo.sh"
			shift
			;;
		--no-build)
			BUILD_ONLY=1
			shift
			;;
		--timeout)
			shift
			if [ "$#" -eq 0 ]; then
				echo "--timeout requires seconds" >&2
				exit 2
			fi
			RUN_TIMEOUT=$1
			shift
			;;
		--no-timeout)
			RUN_TIMEOUT=0
			shift
			;;
		-h|--help)
			usage
			exit 0
			;;
		--)
			shift
			STARTUP="$*"
			break
			;;
		*)
			STARTUP="$*"
			break
			;;
	esac
done

if [ ! -x ./build/src/shale ] || [ ! -x ./build/shalec/shalec ]; then
	if [ "$BUILD_ONLY" -eq 1 ]; then
		echo "build outputs are missing; run: meson compile -C build" >&2
		exit 1
	fi
	meson compile -C build
fi

if [ -n "${DISPLAY:-}" ] || [ -n "${WAYLAND_DISPLAY:-}" ]; then
	echo "warning: DISPLAY/WAYLAND_DISPLAY is set; this helper is intended for a real TTY" >&2
fi

export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/run/user/$(id -u)}
export WLR_BACKENDS=${WLR_BACKENDS:-drm,libinput}
export WLR_RENDERER=$RENDERER
export WLR_LIBINPUT_NO_DEVICES=${WLR_LIBINPUT_NO_DEVICES:-0}
export LIBSEAT_BACKEND=${LIBSEAT_BACKEND:-logind}
LOG_FILE=${SHALE_TTY_LOG:-"$XDG_RUNTIME_DIR/shale-tty-smoke.log"}

echo "Launching shale on TTY"
echo "  XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR"
echo "  WLR_BACKENDS=$WLR_BACKENDS"
echo "  WLR_RENDERER=$WLR_RENDERER"
echo "  LIBSEAT_BACKEND=$LIBSEAT_BACKEND"
echo "  log: $LOG_FILE"
echo "  timeout: ${RUN_TIMEOUT}s (0 disables)"
echo "  startup: $STARTUP"
echo
echo "Companion commands from another TTY/SSH:"
echo "  export XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR"
echo "  ./build/shalec/shalec query -T"
echo "  ./build/shalec/shalec wm -g"
echo "  ./build/shalec/shalec wm --bind Return -- sh -c 'touch /tmp/shale-binding-fired'"
echo "  ./build/shalec/shalec wm -q"
echo
echo "Emergency in-session quit bindings:"
echo "  Ctrl+Alt+BackSpace"
echo "  Ctrl+Alt+Escape"
echo

SESSION_STARTUP="./build/shalec/shalec wm --bind ctrl+alt+BackSpace -- ./build/shalec/shalec wm -q; ./build/shalec/shalec wm --bind ctrl+alt+Escape -- ./build/shalec/shalec wm -q; exec $STARTUP"

# shale writes LOG_FILE itself (-l), rotating it at ~10MB total on disk, so
# stdout/stderr are dropped here rather than redirected to the same path.
if [ "$RUN_TIMEOUT" -gt 0 ]; then
	if command -v timeout >/dev/null 2>&1; then
		exec timeout --foreground "$RUN_TIMEOUT" ./build/src/shale -s "$SESSION_STARTUP" -l "$LOG_FILE" >/dev/null 2>&1
	fi
	echo "warning: timeout command not found; running without auto-exit" >&2
fi

exec ./build/src/shale -s "$SESSION_STARTUP" -l "$LOG_FILE" >/dev/null 2>&1
