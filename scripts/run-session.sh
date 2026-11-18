#!/usr/bin/env bash
# Starts a built shale: nested inside a Wayland or X11 session, or as a DRM session on a TTY.
# usage: scripts/run-session.sh BUILD_DIR [--pixman] [--timeout SECONDS]
# On a TTY it writes $XDG_RUNTIME_DIR/shale.log and shale-session.log.
set -euo pipefail

[ "$#" -ge 1 ] || { echo "usage: $0 BUILD_DIR [--pixman] [--timeout SECONDS]" >&2; exit 2; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build_dir=$root/$1
shift
renderer=${WLR_RENDERER:-gles2}
timeout_s=""
while [ "$#" -gt 0 ]; do
	case "$1" in
		--pixman) renderer=pixman; shift ;;
		--timeout)
			[ "$#" -ge 2 ] || { echo "run-session: --timeout needs seconds" >&2; exit 2; }
			timeout_s=$2; shift 2 ;;
		*) echo "run-session: unknown option '$1'" >&2; exit 2 ;;
	esac
done

export PATH="$build_dir/shalec:$PATH"
export WLR_RENDERER=$renderer

if [ -n "${WAYLAND_DISPLAY:-}" ] || [ -n "${DISPLAY:-}" ]; then
	echo "run-session: nested (WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-} DISPLAY=${DISPLAY:-})"
	exec "$build_dir/src/shale"
fi

command -v dbus-run-session >/dev/null || { echo "run-session: install dbus" >&2; exit 1; }
if [ -z "${XDG_RUNTIME_DIR:-}" ]; then
	XDG_RUNTIME_DIR=/run/user/$(id -u)
	[ -d "$XDG_RUNTIME_DIR" ] || XDG_RUNTIME_DIR=/tmp/shale-runtime-$(id -u)
fi
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
export XDG_RUNTIME_DIR
export WLR_BACKENDS=${WLR_BACKENDS:-drm,libinput}
export LIBSEAT_BACKEND=${LIBSEAT_BACKEND:-logind}
log=${SHALE_LOG_FILE:-"$XDG_RUNTIME_DIR/shale.log"}
session_log=${SHALE_SESSION_LOG:-"$XDG_RUNTIME_DIR/shale-session.log"}
: >"$session_log"
echo "shale log:   $log"
echo "session log: $session_log"
wrap=()
if [ -n "$timeout_s" ]; then
	wrap=(timeout "$timeout_s")
fi
exec dbus-run-session -- "${wrap[@]}" "$build_dir/src/shale" -l "$log" >>"$session_log" 2>&1
