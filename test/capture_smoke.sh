#!/bin/sh
# Screen capture smoke tests on one compositor: sustained wlr-screencopy-v1
# capture of an idle output, then ext-image-copy of a whole output and of one
# foreign toplevel.
#
# Sustained wlr-screencopy-v1 capture (Phase 6 caveat closure).
#
# The one existing screencopy proof (screencopy_client.c's original form)
# only ever captured a single frame and exited -- it never exercised
# repeated capture over an otherwise-idle scene, which is exactly the
# real-world Google Meet / OBS / xdg-desktop-portal-wlr pattern: a portal
# session opens one zwlr_screencopy_frame_v1 per frame, back to back, for
# as long as the share is live, including through periods where nothing
# else on screen is damaging/redrawing.
#
# That gap let a real bug ship: src/output.c's output_frame() only sent
# frame_done / rescheduled when wlr_scene_output_commit() returned true.
# On a failed wlr_output_commit_state() (a transient KMS busy/page-flip
# condition on real DRM -- headless never hits this, which is why nothing
# here catches the exact failure mode) there was no retry, so the whole
# output's frame loop -- not just screencopy -- would silently stall until
# unrelated damage or input happened to reschedule it. Fixed by retrying
# via wlr_output_schedule_frame() on a failed commit.
#
# This script proves the *scheduling* side of that fix (sustained capture
# across idle gaps keeps working) using screencopy_client's new "--frames N
# DELAY_MS" mode. It cannot force a real KMS commit failure under the
# headless backend, so it does not exercise the failure-retry path itself
# -- that needs real hardware, same caveat as the rest of Phase 6.

set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

shale_env
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"
CLIENT_PID=""

cleanup() {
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

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish capture_smoke
