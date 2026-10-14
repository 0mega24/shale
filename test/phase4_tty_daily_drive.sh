#!/bin/sh
set -eu

RENDERER=${WLR_RENDERER:-gles2}
RUN_TIMEOUT=36000
BUILD_ONLY=0
STATUS_INTERVAL=30

usage() {
	cat <<EOF
usage: $0 [--pixman] [--no-build] [--timeout SECONDS|--no-timeout]
          [--status-interval SECONDS]

Launch shale from a real TTY for the Phase 4 daily-drive soak.

This helper does not rely on VT switching after launch. It runs shale
directly under \`timeout\` by default so the session exits even if
Ctrl+Alt+Fn switching does not work on the test machine, and it collects
three observability streams alongside the compositor's own log:
  - a full IPC event stream (\`shalec subscribe --json\`, every event type)
  - a periodic bspwm-style status line + monitor/desktop snapshot
  - a start/end summary once the session exits (exit code, wall time,
    whether shale looks like it crashed vs. was quit cleanly)

Everything shale does at startup -- config, rules, keybinds, autostart
(wallpaper, ssh-agent, polybar, skippy-xd, desktop ring), and idle policy
-- now lives in ~/.config/shale/{init,config,rules,keybinds,autostart,
idle}.lua and applies on its own; this script no longer injects a separate
startup script or a \`bspc\` PATH shim (test/phase4_bspc_path.sh is still
available for scripts that specifically need one, just not used here). It
does still put build/shalec on PATH, since there's no meson install()
target yet and the dotfiles call \`shalec\` directly.

Defaults:
  timeout: 36000 seconds (10 hours)
  status snapshot interval: ${STATUS_INTERVAL}s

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
		--status-interval)
			shift
			if [ "$#" -eq 0 ]; then
				echo "--status-interval requires seconds" >&2
				exit 2
			fi
			STATUS_INTERVAL=$1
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
elif [ ! -x ./build/src/shale ] || [ ! -x ./build/shalec/shalec ]; then
	echo "build outputs are missing; run: meson compile -C build" >&2
	exit 1
fi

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
export WLR_LIBINPUT_NO_DEVICES=${WLR_LIBINPUT_NO_DEVICES:-0}
export LIBSEAT_BACKEND=${LIBSEAT_BACKEND:-logind}
# No meson install() target exists yet (.wiki/archive/docs/phase-audit.md Phase 4), so
# `shalec` isn't on PATH anywhere by default -- and unlike the old
# phase4_bspc_path.sh wrapper this script used to set up, ~/.config/shale's
# keybinds.lua/autostart.lua/rules.lua call `shalec` directly, not `bspc`,
# so they need the real binary reachable by that name.
export PATH="$ROOT/build/shalec:$PATH"

SESSION_DIR=${SHALE_TTY_SESSION_DIR:-"$XDG_RUNTIME_DIR/shale-phase4-session-$(date +%Y%m%d-%H%M%S)"}
mkdir -p "$SESSION_DIR"
LOG_FILE="$SESSION_DIR/shale.log"
EVENTS_FILE="$SESSION_DIR/events.jsonl"
STATUS_FILE="$SESSION_DIR/status.log"
SUMMARY_FILE="$SESSION_DIR/summary.txt"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALEC=$ROOT/build/shalec/shalec

if [ -n "${DISPLAY:-}" ] || [ -n "${WAYLAND_DISPLAY:-}" ]; then
	echo "warning: DISPLAY/WAYLAND_DISPLAY is set; this helper is intended for a real TTY" >&2
fi

cat <<EOF
Launching Phase 4 daily-drive session from TTY
  XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR
  WLR_BACKENDS=$WLR_BACKENDS
  WLR_RENDERER=$WLR_RENDERER
  LIBSEAT_BACKEND=$LIBSEAT_BACKEND
  timeout: ${RUN_TIMEOUT}s (0 disables)

  session dir: $SESSION_DIR
    shale.log    - compositor log (wlr_log, config_lua, etc.), written by
                   shale itself via -l and capped at ~10MB total on disk
                   (rotates to shale.log.old)
    events.jsonl - every IPC event, one JSON object per line
    status.log   - a status snapshot every ${STATUS_INTERVAL}s (wm -g +
                   query -M/-D), so a post-mortem doesn't depend on
                   whatever was on screen at the time
    summary.txt  - written once the session ends: exit code, wall time,
                   last status line seen

  live tail while running, from SSH or another terminal:
    tail -f $LOG_FILE
    tail -f $EVENTS_FILE
    tail -f $STATUS_FILE

Emergency in-session quit bindings (~/.config/shale/keybinds.lua):
  Ctrl+Alt+BackSpace
  Ctrl+Alt+Escape
  Super+Alt+Escape

Companion commands from SSH or another already-open terminal:
  export XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR
  $SHALEC wm -g
  $SHALEC query -T
  $SHALEC wm -q
EOF

START_TIME=$(date +%s)

# --- background observers, started once the socket exists ---
wait_for_socket() {
	i=0
	while [ ! -S "$SOCKET" ]; do
		i=$((i + 1))
		[ "$i" -le 200 ] || return 1
		sleep 0.1
	done
	return 0
}

run_observers() {
	if ! wait_for_socket; then
		echo "observers: shale-socket never appeared, giving up" >>"$STATUS_FILE"
		return
	fi
	"$SHALEC" subscribe --json >"$EVENTS_FILE" 2>&1 &
	echo "$!" >"$SESSION_DIR/subscribe.pid"

	while true; do
		{
			printf '=== %s ===\n' "$(date -Iseconds)"
			"$SHALEC" wm -g 2>&1
			"$SHALEC" query -M 2>&1
			"$SHALEC" query -D 2>&1
		} >>"$STATUS_FILE" 2>&1
		sleep "$STATUS_INTERVAL"
	done
}

run_observers &
OBSERVER_PID=$!

write_summary() {
	exit_code=$1
	end_time=$(date +%s)
	duration=$((end_time - START_TIME))
	{
		printf 'exit code:    %s\n' "$exit_code"
		printf 'wall time:    %ss\n' "$duration"
		last_block_line=$(grep -n '^=== ' "$STATUS_FILE" 2>/dev/null | tail -n 1 | cut -d: -f1)
		if [ -n "${last_block_line:-}" ]; then
			printf 'last status block:\n%s\n' "$(tail -n "+$last_block_line" "$STATUS_FILE")"
		else
			printf 'last status block:  (none captured)\n'
		fi
		if [ "$exit_code" -ne 0 ] && [ "$exit_code" -ne 124 ]; then
			printf 'note:         nonzero, non-timeout exit -- check shale.log for a crash\n'
		elif [ "$exit_code" -eq 124 ]; then
			printf 'note:         hit the --timeout wall clock, not a crash\n'
		fi
	} >"$SUMMARY_FILE"
	cat "$SUMMARY_FILE"
}

cleanup() {
	if [ -f "$SESSION_DIR/subscribe.pid" ]; then
		kill "$(cat "$SESSION_DIR/subscribe.pid")" 2>/dev/null || true
	fi
	kill "$OBSERVER_PID" 2>/dev/null || true
	return 0
}
trap cleanup EXIT INT TERM

set +e
# No display manager/systemd-user on this runit box, so nothing else ever
# starts a D-Bus session bus for a bare-TTY launch -- without one,
# xdg-desktop-portal-wlr (autostart.lua) fails immediately with "failed to
# connect to user bus" and OBS's PipeWire screen-capture source never
# appears. dbus-run-session spins up a session bus and exports
# DBUS_SESSION_BUS_ADDRESS for shale and everything it autostarts.
# shale writes shale.log itself (-l), rotating it at ~10MB total on disk, so
# stdout/stderr are dropped here rather than redirected to the same path --
# redirecting both would double the content shale already logs internally
# and race two writers on one file.
if [ "$RUN_TIMEOUT" -gt 0 ] && command -v timeout >/dev/null 2>&1; then
	dbus-run-session -- timeout --foreground "$RUN_TIMEOUT" ./build/src/shale -l "$LOG_FILE" >/dev/null 2>&1
	SHALE_EXIT=$?
else
	dbus-run-session -- ./build/src/shale -l "$LOG_FILE" >/dev/null 2>&1
	SHALE_EXIT=$?
fi
set -e

cleanup
trap - EXIT INT TERM
write_summary "$SHALE_EXIT"
exit "$SHALE_EXIT"
