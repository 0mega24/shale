#!/bin/sh
# Exercise the modern portal path: enumerate a foreign toplevel, create an
# ext-image capture source, and copy a frame through SHM. The target client is
# exactly 100x100; a larger result means compositor decorations or another
# part of the desktop scene leaked into the supposedly isolated window source.

set -u
FAILURES=0

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"
SHALE_PID=""
CLIENT_PID=""

cleanup() {
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

WLR_BACKENDS=headless WLR_RENDERER=gles2 WLR_LIBINPUT_NO_DEVICES=1 \
	"$SHALE_BIN" >"$SHALE_LOG" 2>&1 &
SHALE_PID=$!

i=0
while [ ! -S "$SOCKET" ]; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		fail "shale never created $SOCKET"
		cat "$SHALE_LOG" >&2
		exit 1
	fi
	sleep 0.1
done

SHALE_HEADLESS_APP_ID=capture-target WAYLAND_DISPLAY=wayland-0 \
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"


if [ "${SHALE_CAPTURE_OUTPUT:-0}" = 1 ]; then
 out=$(WAYLAND_DISPLAY=wayland-0 timeout 20 "$EXT_IMAGE_COPY_CLIENT_BIN" --output 2>&1)
 status=$?
 if [ "$status" -ne 0 ]; then fail "output image-copy failed $status: $out"; fi
 case "$out" in
  *"captured-output 1280x720"*) ;;
  *) fail "expected full output frame: $out" ;;
 esac
 shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
 SHALE_PID=""
 [ "$FAILURES" -eq 0 ] || exit 1
 echo "ext output image-copy: all checks passed"
 exit 0
fi
out=$(WAYLAND_DISPLAY=wayland-0 timeout 20 \
	"$EXT_IMAGE_COPY_CLIENT_BIN" capture-target 2>&1)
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

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "ext_image_copy_smoke: all checks passed"
