#!/bin/sh
set -eu

RENDERER=${WLR_RENDERER:-gles2}
RUN_TIMEOUT=36000
BUILD_ONLY=0

usage() {
	cat <<EOF
usage: $0 [--pixman] [--no-build] [--timeout SECONDS|--no-timeout]

Launch shale from a real TTY for the Phase 4 daily-drive soak.

This helper does not rely on VT switching after launch. It installs a
repo-local bspc wrapper, starts shale with emergency quit bindings, and runs
under timeout by default so the session exits even if Ctrl+Alt+Fn switching
does not work on the test machine.

Defaults:
  timeout: 36000 seconds (10 hours)
  startup: test/phase4_daily_startup.sh

Before launching from the TTY, starting an SSH session from another machine
or another already-open terminal is strongly recommended. Companion commands:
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
		*)
			usage >&2
			exit 2
			;;
	esac
done

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

if [ "$BUILD_ONLY" -eq 0 ]; then
	meson compile -C build
elif [ ! -x ./build/src/shale ] || [ ! -x ./build/shalec/shalec ] || [ ! -x ./build/shale-hkd/shale-hkd ]; then
	echo "build outputs are missing; run: meson compile -C build" >&2
	exit 1
fi

WRAPPER_OUTPUT=$(./test/phase4_bspc_path.sh)
WRAPPER_DIR=$ROOT/build/phase4-bspc-path

if [ -z "${XDG_RUNTIME_DIR:-}" ]; then
	if [ -d "/run/user/$(id -u)" ]; then
		XDG_RUNTIME_DIR=/run/user/$(id -u)
	else
		XDG_RUNTIME_DIR=/tmp/shale-runtime-$(id -u)
	fi
fi
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"

export PATH=$WRAPPER_DIR:$ROOT/build/shalec:$PATH
export SHALE_ROOT=$ROOT
export XDG_RUNTIME_DIR
export WLR_BACKENDS=${WLR_BACKENDS:-drm,libinput}
export WLR_RENDERER=$RENDERER
export WLR_LIBINPUT_NO_DEVICES=${WLR_LIBINPUT_NO_DEVICES:-0}
export LIBSEAT_BACKEND=${LIBSEAT_BACKEND:-logind}
LOG_FILE=${SHALE_TTY_LOG:-"$XDG_RUNTIME_DIR/shale-phase4-tty.log"}

if [ -n "${DISPLAY:-}" ] || [ -n "${WAYLAND_DISPLAY:-}" ]; then
	echo "warning: DISPLAY/WAYLAND_DISPLAY is set; this helper is intended for a real TTY" >&2
fi

cat <<EOF
$WRAPPER_OUTPUT

Launching Phase 4 daily-drive session from TTY
  XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR
  WLR_BACKENDS=$WLR_BACKENDS
  WLR_RENDERER=$WLR_RENDERER
  LIBSEAT_BACKEND=$LIBSEAT_BACKEND
  PATH prefix=$WRAPPER_DIR:$ROOT/build/shalec
  log: $LOG_FILE
  timeout: ${RUN_TIMEOUT}s (0 disables)

Emergency in-session quit bindings:
  Ctrl+Alt+BackSpace
  Ctrl+Alt+Escape
  Super+Alt+Escape

Companion quit from SSH or another already-open terminal:
  export XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR
  $ROOT/build/shalec/shalec wm -q

Workspace checks from SSH or another already-open terminal:
  $ROOT/build/shalec/shalec query -D
  $ROOT/build/shalec/shalec workspace -f 2
  $ROOT/build/shalec/shalec workspace -f 1
EOF

SESSION_STARTUP="i=0; while [ ! -S \"\$XDG_RUNTIME_DIR/shale-socket\" ]; do i=\$((i + 1)); [ \"\$i\" -le 100 ] || exit 1; sleep 0.1; done; ./build/shalec/shalec wm --bind ctrl+alt+BackSpace -- ./build/shalec/shalec wm -q; ./build/shalec/shalec wm --bind ctrl+alt+Escape -- ./build/shalec/shalec wm -q; ./build/shalec/shalec wm --bind super+alt+Escape -- ./build/shalec/shalec wm -q; exec ./test/phase4_daily_startup.sh"

if [ "$RUN_TIMEOUT" -gt 0 ]; then
	if command -v timeout >/dev/null 2>&1; then
		exec timeout --foreground "$RUN_TIMEOUT" ./build/src/shale -s "$SESSION_STARTUP" >"$LOG_FILE" 2>&1
	fi
	echo "warning: timeout command not found; running without auto-exit" >&2
fi

exec ./build/src/shale -s "$SESSION_STARTUP" >"$LOG_FILE" 2>&1
