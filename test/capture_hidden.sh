#!/bin/sh
# shale-abk6.11: a captured window keeps drawing when it is hidden between its commit and the next
# frame of its screen. It draws as a browser does, one frame per frame callback, so it stands still
# for ever when nobody answers. Each way to hide it has rounds, because the moment is random.

set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

shale_env
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"
CAPTURE_LOG="$XDG_RUNTIME_DIR/capture.log"
POWER_LOG="$XDG_RUNTIME_DIR/power.log"
CLIENT_PID="" CAPTURE_PID="" POWER_PID="" COVER_PID=""

cleanup() {
	for pid in $CAPTURE_PID $CLIENT_PID $POWER_PID $COVER_PID $SHALE_PID; do
		kill "$pid" 2>/dev/null
	done
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

shalec() {
	"$SHALEC_BIN" "$@" || fail "shalec $* failed"
}
id_of() {
	"$SHALEC_BIN" query --windows | APP="$1" python3 -c '
import json, os, sys
print([w["id"] for w in json.load(sys.stdin) if w["app_id"] == os.environ["APP"]][0])'
}
frames_after() {
	[ "$(grep -c '^frame ' "$CAPTURE_LOG")" -gt "$1" ]
}
draws() {
	wait_until "no new frame of the window: $1" 5 frames_after $(($(grep -c '^frame ' "$CAPTURE_LOG") + 3)) && return
	pid_gone "$CLIENT_PID" && echo "the window is gone: $(tail -n1 "$CLIENT_LOG")"
	pid_gone "$CAPTURE_PID" && echo "the capture is gone: $(tail -n1 "$CAPTURE_LOG")"
	echo "$("$SHALEC_BIN" query --windows)"
	return 1
}
# keeps_drawing <how it is hidden> <command that hides> <command that shows>
keeps_drawing() {
	for round in 1 2 3 4; do
		draws "shown, before $1, round $round" || return
		eval "$2"
		sleep 0.05
		draws "hidden by $1, round $round" || {
			eval "$3"
			return
		}
		eval "$3"
	done
}
# A headless screen has no refresh rate until it gets a mode, and then the capture paces the window.
plug_in() {
	kill -USR2 "$SHALE_PID"
	wait_until "plug in" 5 live_monitors "$1"
	shalec monitor "HEADLESS-$1" --mode 1280x720@60
}
unplug() {
	kill -HUP "$SHALE_PID"
	wait_until "unplug" 5 live_monitors "$1"
}
live_monitors() {
	[ "$("$SHALEC_BIN" query -M --json | grep -o '"enabled":true' | wc -l)" -eq "$1" ]
}
power() {
	count=$(grep -c "^done $1" "$POWER_LOG")
	echo "$1" >&4
	wait_until "power $1" 5 power_done "$1" "$count"
}
power_done() {
	[ "$(grep -c "^done $1" "$POWER_LOG")" -gt "$2" ]
}
# start_window [variable]: the window that draws, and a capture that asks for frame after frame
start_window() {
	: >"$CAPTURE_LOG" # here, not in the background: draws counts its lines
	exec 3<>"$XDG_RUNTIME_DIR/client.cmd"
	env "$@" SHALE_HEADLESS_APP_ID=kept SHALE_HEADLESS_BENCHMARK=1 SHALE_HEADLESS_BENCH_SIZE=1280x720 \
		WAYLAND_DISPLAY=wayland-0 "$HEADLESS_CLIENT_BIN" <&3 >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	echo "animate 10000 0" >&3
	id=$(id_of kept)
	WAYLAND_DISPLAY=wayland-0 "$EXT_IMAGE_COPY_CLIENT_BIN" kept --frames 1000000 >"$CAPTURE_LOG" 2>&1 &
	CAPTURE_PID=$!
}
stop_window() {
	kill "$CAPTURE_PID" "$CLIENT_PID"
	wait "$CAPTURE_PID" "$CLIENT_PID" 2>/dev/null
}

shale_start "$SHALE_BIN"
mkfifo "$XDG_RUNTIME_DIR/client.cmd" "$XDG_RUNTIME_DIR/power.cmd"
shalec config animation.profile none
shalec monitor HEADLESS-1 --mode 1280x720@60
shalec monitor -a other

start_window
keeps_drawing "a workspace switch" "shalec desktop -f other" "shalec desktop -f Desktop"
keeps_drawing "the hidden flag" "shalec node $id -g hidden=on" "shalec node $id -g hidden=off"
keeps_drawing "a move to a hidden workspace" "shalec node $id -d other" "shalec node $id -d Desktop"

shalec node "$id" -f
shalec scratchpad demote
shalec scratchpad toggle last
keeps_drawing "the scratchpad" "shalec scratchpad hide" "shalec scratchpad toggle last"
shalec scratchpad promote last
id=$(id_of kept)

SHALE_HEADLESS_APP_ID=cover SHALE_HEADLESS_BENCHMARK=1 SHALE_HEADLESS_BENCH_SIZE=1280x720 \
	SHALE_HEADLESS_OPAQUE=1 WAYLAND_DISPLAY=wayland-0 "$HEADLESS_CLIENT_BIN" <&3 \
	>"$XDG_RUNTIME_DIR/cover.log" 2>&1 &
COVER_PID=$!
wait_for_mapped_client "$XDG_RUNTIME_DIR/cover.log"
cover=$(id_of cover)
keeps_drawing "a fullscreen window" "shalec node $cover -t fullscreen" "shalec node $cover -t tiled"
kill "$COVER_PID"
wait "$COVER_PID" 2>/dev/null
COVER_PID=""

keeps_drawing "an unplug of the last screen" "unplug 0" "plug_in 1"

exec 4<>"$XDG_RUNTIME_DIR/power.cmd"
WAYLAND_DISPLAY=wayland-0 "$DESKTOP_PROTOCOL_CLIENT_BIN" <&4 >"$POWER_LOG" 2>&1 &
POWER_PID=$!
wait_until "the power client" 5 grep -q ready "$POWER_LOG"
for fade in 0 50; do
	shalec config idle.power_fade_duration_ms $fade
	keeps_drawing "power off with a fade of $fade ms" "power off" "power on"
done
kill "$POWER_PID"
wait "$POWER_PID" 2>/dev/null
POWER_PID=""
stop_window

start_window SHALE_HEADLESS_BENCH_SUB=1
keeps_drawing "a workspace switch, on a subsurface" "shalec desktop -f other" "shalec desktop -f Desktop"
stop_window

plug_in 2
shalec group -r side unknown:unknown:HEADLESS-2
shalec group --policy side park
shalec monitor -f HEADLESS-2
start_window
keeps_drawing "an unplug that parks it" "unplug 1" "plug_in 2"
keeps_drawing "its screen disabled" "shalec monitor HEADLESS-2 --enabled false" \
	"shalec monitor HEADLESS-2 --enabled true"
stop_window

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish capture_hidden
