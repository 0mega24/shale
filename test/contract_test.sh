#!/bin/sh
# Layer 2 contract test (docs/testing.md): drives a real headless `shale`
# over the real IPC socket with the real `shalec` client, proving the
# transport/parser/exec/event-bus pipeline works end to end. Not every
# subject/verb pair is scripted here -- see the archived project notes Phase 3 scope
# notes for what's covered.
#
# Split by subject under test/contract/. Usage: contract_test.sh <fragment>...; test/meson.build
# registers one meson test per family. Fragments are sourced in turn and share this script's
# shell state (FAILURES, SHALEC_BIN, SHALE_PID, etc).
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

shale_env
SUB_OUT="$XDG_RUNTIME_DIR/subscribe.out"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"
CLIENT_LOG2="$XDG_RUNTIME_DIR/client2.log"
CLIENT_LOG3="$XDG_RUNTIME_DIR/client3.log"

CLIENT_PID=""
CLIENT_PID2=""
CLIENT_PID3=""
SUB_PID=""

cleanup() {
	[ -n "$SUB_PID" ] && kill -CONT "$SUB_PID" 2>/dev/null && kill "$SUB_PID" 2>/dev/null
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$CLIENT_PID2" ] && kill "$CLIENT_PID2" 2>/dev/null
	[ -n "$CLIENT_PID3" ] && kill "$CLIENT_PID3" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

shale_start "$SHALE_BIN"

# Fragments run in the order given. wm_restart_hard re-execs the process (see that fragment),
# so it must be last; daily_bugs and group create their own desktops, so they go after the
# fragments that assume the fixed desktop ring.
for fragment in "$@"; do
	. "$SCRIPT_DIR/contract/$fragment.sh"
done

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish contract_test
