#!/bin/sh
# Screen capture smoke tests on one compositor: sustained wlr-screencopy-v1
# capture of an idle output, then ext-image-copy of a whole output and of one
# foreign toplevel.
#
# Sustained wlr-screencopy-v1 capture: a portal session opens one frame after
# another over an idle scene, which the single-frame screencopy proof never did.
#
# src/output.c's output_frame() once stalled the whole output loop after a failed
# commit (a transient KMS busy condition). Headless never hits that, so this
# script proves only the scheduling side: capture keeps working across idle gaps.

set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

shale_env
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"
CLIENT_PID=""
CAPTURE_PID=""

cleanup() {
	[ -n "$CAPTURE_PID" ] && kill "$CAPTURE_PID" 2>/dev/null
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

shale_start "$SHALE_BIN"

# 8 frames, 150ms apart: each gap is long enough that the scene is fully
# idle (no damage) between captures, so every frame after the first can
# only be delivered via the needs_frame -> schedule_frame -> commit path,
# not by piggy-backing on unrelated redraw.
out=$(WAYLAND_DISPLAY=wayland-0 timeout 20 "$SCREENCOPY_CLIENT_BIN" --frames 8 150 2>&1)
status=$?
if [ "$status" -ne 0 ]; then
	fail "screencopy_client --frames 8 150 exited $status: $out"
fi

frame_lines=$(printf '%s\n' "$out" | grep -c '^captured ')
[ "$frame_lines" -eq 8 ] ||
	fail "expected 8 successful captures, got $frame_lines: $out"

# The modern portal path: enumerate a foreign toplevel, create an ext-image
# capture source, and copy a frame through SHM. The target client is exactly
# 100x100; a larger result means compositor decorations or another part of the
# desktop scene leaked into the supposedly isolated window source. It maps
# after the screencopy run so that run sees an idle scene.
SHALE_HEADLESS_APP_ID=capture-target WAYLAND_DISPLAY=wayland-0 \
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"

out=$(WAYLAND_DISPLAY=wayland-0 timeout 20 "$EXT_IMAGE_COPY_CLIENT_BIN" --output 2>&1)
status=$?
if [ "$status" -ne 0 ]; then
	fail "output image-copy failed $status: $out"
fi
case "$out" in
	*"captured-output 1280x720"*) ;;
	*) fail "expected full output frame: $out" ;;
esac

out=$(WAYLAND_DISPLAY=wayland-0 timeout 20 "$EXT_IMAGE_COPY_CLIENT_BIN" capture-target 2>&1)
status=$?
if [ "$status" -ne 0 ]; then
	fail "ext image-copy window capture exited $status: $out"
fi
case "$out" in
	*"captured-window 100x100"*) ;;
	*) fail "expected an isolated 100x100 window frame, got: $out" ;;
esac

# shale-2cc.13: a window on a hidden desktop is suspended, except while a capture session holds
# it. The client draws as browsers do: one frame per frame callback, none while suspended.
kill "$CLIENT_PID"
wait "$CLIENT_PID" 2>/dev/null
mkfifo "$XDG_RUNTIME_DIR/client.cmd"
exec 3<>"$XDG_RUNTIME_DIR/client.cmd"
SHALE_HEADLESS_APP_ID=hidden-target SHALE_HEADLESS_BENCHMARK=1 SHALE_HEADLESS_BENCH_SIZE=128x128 \
	WAYLAND_DISPLAY=wayland-0 "$HEADLESS_CLIENT_BIN" <&3 >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"
echo "animate 10000 1" >&3
"$SHALEC_BIN" monitor -a hidden-other || fail "monitor -a hidden-other failed"
"$SHALEC_BIN" desktop -f hidden-other || fail "desktop -f hidden-other failed"
wait_until "hidden window: not suspended without a capture" 5 count_matches "$CLIENT_LOG" '^suspended$' 1

out=$(WAYLAND_DISPLAY=wayland-0 timeout 10 "$EXT_IMAGE_COPY_CLIENT_BIN" hidden-target --frames 10 2>&1) ||
	fail "hidden window: its capture stopped: $out"
count_matches "$CLIENT_LOG" '^resumed$' 1 ||
	fail "hidden window: suspended during its capture: $(cat "$CLIENT_LOG")"
wait_until "hidden window: not suspended after its capture" 5 count_matches "$CLIENT_LOG" '^suspended$' 2
# The Overview asks through the same counter.
"$SHALEC_BIN" overview open || fail "overview open failed"
wait_until "hidden window: suspended while its card is shown" 5 count_matches "$CLIENT_LOG" '^resumed$' 2
"$SHALEC_BIN" overview close || fail "overview close failed"
wait_until "hidden window: not suspended after the Overview" 5 count_matches "$CLIENT_LOG" '^suspended$' 3

# A window that goes away ends its sessions.
CAPTURE_LOG="$XDG_RUNTIME_DIR/capture.log"
capture_hold() {
	WAYLAND_DISPLAY=wayland-0 "$EXT_IMAGE_COPY_CLIENT_BIN" "$1" --wait-stopped >"$CAPTURE_LOG" 2>&1 &
	CAPTURE_PID=$!
	wait_until "capture of $1 never started" 5 grep -q capture-session-ready "$CAPTURE_LOG" ||
		cat "$CAPTURE_LOG" >&2
}
capture_hold hidden-target
kill "$CLIENT_PID"
wait "$CLIENT_PID" 2>/dev/null
wait "$CAPTURE_PID" || fail "capture of a closed window did not stop: $(cat "$CAPTURE_LOG")"

# Shale quits cleanly while a session holds a window.
SHALE_HEADLESS_APP_ID=quit-target WAYLAND_DISPLAY=wayland-0 "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"
capture_hold quit-target

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish capture_smoke
