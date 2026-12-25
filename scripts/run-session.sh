#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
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
# As in contrib/shale-session: without it, Java Swing windows stay blank.
export _JAVA_AWT_WM_NONREPARENTING="${_JAVA_AWT_WM_NONREPARENTING:-1}"

wrap=()
if [ -n "$timeout_s" ]; then
	wrap=(timeout --foreground "$timeout_s")
fi
command -v dbus-run-session >/dev/null || { echo "run-session: install dbus" >&2; exit 1; }

if [ -n "${WAYLAND_DISPLAY:-}" ] || [ -n "${DISPLAY:-}" ]; then
	echo "run-session: nested (WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-} DISPLAY=${DISPLAY:-})"
	# The user's autostart and idle actions would act on the outer desktop (its D-Bus display, bar,
	# lock and suspend). Links keep the config of every program; shale gets a wrapper init.lua. The
	# folder stays for the next run, so nothing has to outlive the exec to remove it.
	config=${XDG_CONFIG_HOME:-$HOME/.config}
	nested=${XDG_RUNTIME_DIR:-/tmp/shale-runtime-$(id -u)}/shale-nested
	rm -rf -- "$nested"
	mkdir -p "$nested/shale"
	if [ -d "$config" ]; then
		find -H "$config" -mindepth 1 -maxdepth 1 ! -name shale -exec ln -s -t "$nested" -- {} +
	fi
	if [ -d "$config/shale" ]; then
		find -H "$config/shale" -mindepth 1 -maxdepth 1 ! -name init.lua \
			-exec ln -s -t "$nested/shale" -- {} +
	fi
	for init in "$config/shale/init.lua" /etc/xdg/shale/init.lua; do
		[ -f "$init" ] || continue
		cat >"$nested/shale/init.lua" <<-EOF
			autostart = function() end
			idle = function() end
			package.path = [[${init%/*}/?.lua;${init%/*}/?/init.lua;]] .. package.path
			dofile([[$init]])
		EOF
		break
	done
	export XDG_CONFIG_HOME=$nested
	# dbus-run-session does not pass a signal on: shale and the bus end with their parent.
	exec "${wrap[@]}" dbus-run-session --dbus-daemon="$root/scripts/dbus-daemon-with-parent.sh" -- \
		setpriv --pdeathsig TERM "$build_dir/src/shale"
fi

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
exec dbus-run-session -- "${wrap[@]}" "$build_dir/src/shale" -l "$log" >>"$session_log" 2>&1
