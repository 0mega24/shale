#!/bin/sh
# Confirm that an ordinary portal/helper client can see capture protocols while
# a child connection carrying a Wayland security context cannot bypass the
# portal and bind those privileged globals directly.

set -u
FAILURES=0

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
. "$SCRIPT_DIR/contract/lib.sh"

shale_env

cleanup() {
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

shale_start "$SHALE_BIN"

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

finish security_context_smoke
