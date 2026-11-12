#!/bin/sh
# Layer 2 contract test (docs/testing.md): drives a real headless `shale`
# over the real IPC socket with the real `shalec` client, proving the
# transport/parser/exec/event-bus pipeline works end to end. Not every
# subject/verb pair is scripted here -- see the archived project notes Phase 3 scope
# notes for what's covered.
#
# Split by subject under test/contract/ so a failure points at one command
# family; each fragment is sourced in turn and shares this script's shell
# state (FAILURES, SHALEC_BIN, SHALE_PID, etc).
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
SUB_OUT="$XDG_RUNTIME_DIR/subscribe.out"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"
CLIENT_LOG2="$XDG_RUNTIME_DIR/client2.log"
CLIENT_LOG3="$XDG_RUNTIME_DIR/client3.log"

SHALE_PID=""
CLIENT_PID=""
CLIENT_PID2=""
CLIENT_PID3=""
SUB_PID=""

cleanup() {
	[ -n "$SUB_PID" ] && kill "$SUB_PID" 2>/dev/null
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$CLIENT_PID2" ] && kill "$CLIENT_PID2" 2>/dev/null
	[ -n "$CLIENT_PID3" ] && kill "$CLIENT_PID3" 2>/dev/null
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

. "$SCRIPT_DIR/contract/overview.sh"
. "$SCRIPT_DIR/contract/query.sh"
. "$SCRIPT_DIR/contract/desktop.sh"
. "$SCRIPT_DIR/contract/config.sh"
. "$SCRIPT_DIR/contract/wm.sh"
. "$SCRIPT_DIR/contract/rule.sh"
. "$SCRIPT_DIR/contract/subscribe.sh"
. "$SCRIPT_DIR/contract/monitor.sh"
. "$SCRIPT_DIR/contract/monitor_hotplug.sh"
. "$SCRIPT_DIR/contract/scratchpad.sh"
. "$SCRIPT_DIR/contract/node.sh"
. "$SCRIPT_DIR/contract/transient.sh"
. "$SCRIPT_DIR/contract/waybar.sh"
. "$SCRIPT_DIR/contract/framing.sh"
. "$SCRIPT_DIR/contract/client_kill.sh"
. "$SCRIPT_DIR/contract/unknown.sh"

# Runs after every other subject fragment: declares/activates roles and
# groups and creates its own desktops, which would otherwise disturb the
# fixed desktop-ring/window assumptions baked into the fragments above.
. "$SCRIPT_DIR/contract/daily_bugs.sh"
. "$SCRIPT_DIR/contract/group.sh"

# Must run last: wm -R disconnects clients and re-execs the process, so
# nothing after it can assume prior state (see contract/wm_restart_hard.sh).
. "$SCRIPT_DIR/contract/wm_restart_hard.sh"

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "contract_test: all checks passed"
exit 0
