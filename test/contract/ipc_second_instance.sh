#!/bin/sh
# shale-bf9.26: a second shale on the same XDG_RUNTIME_DIR must not take or delete the first
# one's IPC socket. It binds its own path, exports SHALE_SOCKET and removes only its own socket.
# shale-12g, shale-l9p: a start error (backend, Wayland socket, IPC socket) ends with status 1.
# shale-70a: the socket path appears only once it accepts clients; slow_listen.so delays listen().
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
FAILURES=0
. "$SCRIPT_DIR/../support/lib.sh"

unset SHALE_SOCKET
shale_env
SHALE_LOG="$XDG_RUNTIME_DIR/shale-a.log"
SECOND_PID=""

cleanup() {
	[ -n "$SECOND_PID" ] && kill "$SECOND_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

shale_start LD_PRELOAD="$SLOW_LISTEN_SO" "$SHALE_BIN"
"$SHALEC_BIN" query -M >/dev/null 2>&1 || fail "$SOCKET refused a client: it exists before it listens"
first_pid=$SHALE_PID
inode_before=$(ls -i "$SOCKET" | cut -d' ' -f1)

# shellcheck disable=SC2086 # word splitting of the VAR=value list is intended
env $HEADLESS_ENV "$SHALE_BIN" -s 'echo "$SHALE_SOCKET" > "$XDG_RUNTIME_DIR/second-socket"' \
	>"$XDG_RUNTIME_DIR/shale-b.log" 2>&1 &
SECOND_PID=$!
wait_until "the second shale never started its startup command with SHALE_SOCKET" 10 test -s "$XDG_RUNTIME_DIR/second-socket" || {
	cat "$XDG_RUNTIME_DIR/shale-b.log" >&2
	exit 1
}
second_socket=$(cat "$XDG_RUNTIME_DIR/second-socket")

[ "$second_socket" != "$SOCKET" ] || fail "the second shale reused $SOCKET"
[ "$(ls -i "$SOCKET" | cut -d' ' -f1)" = "$inode_before" ] ||
	fail "the second shale replaced the first one's socket"

SHALE_SOCKET=$second_socket "$SHALEC_BIN" wm -q >/dev/null 2>&1 || fail "wm -q on SHALE_SOCKET failed"
wait "$SECOND_PID"
SECOND_PID=""
[ -S "$SOCKET" ] || fail "the second shale's exit removed $SOCKET"
[ ! -e "$second_socket" ] || fail "the second shale left $second_socket behind"
"$SHALEC_BIN" query -M >/dev/null 2>&1 || fail "the first shale no longer answers on $SOCKET"
kill -0 "$first_pid" 2>/dev/null || fail "the first shale is gone"

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

# start_fails TEXT [VAR=value]: the start logs TEXT and ends with status 1.
start_fails() {
	text=$1
	shift
	# shellcheck disable=SC2086 # word splitting of the VAR=value list is intended
	env $HEADLESS_ENV "$@" timeout 10 "$SHALE_BIN" >"$SHALE_LOG" 2>&1 </dev/null
	status=$?
	[ "$status" -eq 1 ] || fail "the start error '$text' ended with status $status, not 1"
	grep -q "$text" "$SHALE_LOG" || fail "the log does not have '$text'"
}
[ -n "${BUNDLED:-}" ] || start_fails 'failed to start the backend' LD_PRELOAD="$FAIL_BACKEND_START_SO"
start_fails 'failed to add a Wayland socket' XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR/missing"
mkdir -p "$SOCKET.tmp/used"
start_fails 'failed to start IPC socket'
[ "$FAILURES" -eq 0 ] && echo "ipc second instance: PASS"
exit "$FAILURES"
