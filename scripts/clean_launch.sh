#!/bin/sh
# Clean-build shale and launch it directly with bounded Shale logging plus a
# per-run session log for output inherited by autostarted programs.
set -eu

BUILD_DIR=build-release
RENDERER=${WLR_RENDERER:-gles2}

usage() {
	cat <<EOF
usage: $0 [--build-dir DIR] [--pixman]

Wipes BUILD_DIR's compiled artifacts (\`meson compile --clean\`), rebuilds,
then execs ./BUILD_DIR/src/shale directly. Logs are written to
\$XDG_RUNTIME_DIR/shale.log (Shale/wlroots, size-rotated) and
\$XDG_RUNTIME_DIR/shale-session.log (including autostarted programs).
Must be run from a real TTY (DRM/logind seat), same as
test/phase4_tty_daily_drive.sh.

Defaults: build dir=$BUILD_DIR renderer=$RENDERER
EOF
}

while [ "$#" -gt 0 ]; do
	case "$1" in
		--build-dir)
			shift
			[ "$#" -gt 0 ] || { echo "--build-dir requires a path" >&2; exit 2; }
			BUILD_DIR=$1
			shift
			;;
		--pixman)
			RENDERER=pixman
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

if [ ! -d "$BUILD_DIR" ]; then
	echo "$BUILD_DIR does not exist; run: meson setup $BUILD_DIR --buildtype=debugoptimized" >&2
	exit 1
fi

if meson introspect "$BUILD_DIR" --buildoptions 2>/dev/null |
	grep -q '"name": "optimization", "value": "0"'; then
	echo "warning: $BUILD_DIR is unoptimized (-O0); blur and animations will be slow." >&2
	echo "         run: meson configure $BUILD_DIR --buildtype=debugoptimized" >&2
fi

meson compile -C "$BUILD_DIR" --clean
meson compile -C "$BUILD_DIR"

if [ -z "${XDG_RUNTIME_DIR:-}" ]; then
	if [ -d "/run/user/$(id -u)" ]; then
		XDG_RUNTIME_DIR=/run/user/$(id -u)
	else
		XDG_RUNTIME_DIR=/tmp/shale-runtime-$(id -u)
	fi
fi
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"

export XDG_RUNTIME_DIR
export WLR_BACKENDS=${WLR_BACKENDS:-drm,libinput}
export WLR_RENDERER=$RENDERER
export LIBSEAT_BACKEND=${LIBSEAT_BACKEND:-logind}
export PATH="$ROOT/$BUILD_DIR/shalec:$PATH"

LOG_FILE=${SHALE_LOG_FILE:-"$XDG_RUNTIME_DIR/shale.log"}
SESSION_LOG=${SHALE_SESSION_LOG:-"$XDG_RUNTIME_DIR/shale-session.log"}
: >"$SESSION_LOG"

if [ -n "${DISPLAY:-}" ] || [ -n "${WAYLAND_DISPLAY:-}" ]; then
	echo "warning: DISPLAY/WAYLAND_DISPLAY is set; this helper is intended for a real TTY" >&2
fi

echo "shale log:   $LOG_FILE"
echo "session log: $SESSION_LOG"
exec dbus-run-session -- "$ROOT/$BUILD_DIR/src/shale" -l "$LOG_FILE" \
	>>"$SESSION_LOG" 2>&1
