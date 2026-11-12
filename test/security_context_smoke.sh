#!/bin/sh
# Confirm that an ordinary portal/helper client can see capture protocols while
# a child connection carrying a Wayland security context cannot bypass the
# portal and bind those privileged globals directly.

set -u
FAILURES=0

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
SHALE_PID=""

cleanup() {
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

out=$(WAYLAND_DISPLAY=wayland-0 timeout 20 "$SECURITY_CONTEXT_CLIENT_BIN" 2>&1)
status=$?
if [ "$status" -ne 0 ]; then
	fail "security-context capture filter exited $status: $out"
fi
case "$out" in
	*"capture-globals=0 security-manager=hidden"*) ;;
	*) fail "capture globals were exposed to a sandboxed client: $out" ;;
esac

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "security_context_smoke: all checks passed"
