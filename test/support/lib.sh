# Shared helpers sourced by every test/contract/*.sh fragment. Not
# executable on its own -- test/contract/parts.sh sources it before sourcing
# the per-subject fragments so they all share FAILURES/fail/expect_fail.

fail() {
	echo "FAIL: $1" >&2
	FAILURES=$((FAILURES + 1))
}

expect_fail() {
	desc="$1"
	shift
	out=$("$@" 2>&1)
	status=$?
	if [ "$status" -eq 0 ]; then
		fail "$desc unexpectedly succeeded"
		return
	fi
	case "$out" in
		*"${EXPECT_FAIL_CONTAINS:-}"*) ;;
		*) fail "$desc expected error containing '${EXPECT_FAIL_CONTAINS:-}', got '$out'" ;;
	esac
}

# wait_until <desc> <timeout-seconds> <command...>: polls the command every
# 0.05 s until it succeeds. On timeout it fails with desc and the last output.
# The budget is timeout*20 polls, so a slow command stretches the wall time.
wait_until() {
	_wu_desc=$1
	_wu_left=$(($2 * 20))
	shift 2
	while ! _wu_out=$("$@" 2>&1); do
		_wu_left=$((_wu_left - 1))
		if [ "$_wu_left" -le 0 ]; then
			fail "$_wu_desc (last output: $_wu_out)"
			return 1
		fi
		sleep 0.05
	done
}

# wait_for_mapped_client <log> [timeout-seconds, default 5]: call it right after
# `client >log &`. The logs are reused, so a "mapped" line counts only once the client ($!) has
# its stdout on <log>: the fork truncates <log> late under load (shale-itd). The client prints
# "mapped" after a roundtrip, so the compositor has mapped the window by then.
client_logged_mapped() {
	[ "/proc/$2/fd/1" -ef "$1" ] && grep -q mapped "$1"
}

wait_for_mapped_client() {
	wait_until "client never reported mapped" "${2:-5}" client_logged_mapped "$1" "$!" || {
		cat "$1" >&2
		return 1
	}
}

# state <python> [arg...]: runs it with the state of shale: `s` is a Stream (test/support/stream.py), `windows` are its
# windows outside the scratchpad, `monitors` its connected monitors from left to right, and `args` the arguments.
state() {
	PYTHONPATH="$SCRIPT_DIR/../support" python3 -c '
import os, pathlib, stream, sys, types
s = stream.Stream(types.SimpleNamespace(path=pathlib.Path(os.environ["XDG_RUNTIME_DIR"])))
s.apply()
windows, args = s.listed(), sys.argv[2:]
monitors = sorted((m for m in s.monitors.values() if m["connected"]), key=lambda m: m["box"]["x"])
exec(sys.argv[1])' "$@"
}

# focused <monitor|subspace>: its name. focused window: the id.
focused() {
	state 'print(s.focus["window"] if args[0] == "window" else s.focused(args[0]))' "$1"
}

monitor_count() {
	state 'print(len(monitors))'
}

monitor_count_is() {
	[ "$(monitor_count)" -eq "$1" ]
}

wait_for_monitor_count() {
	wait_until "$2: monitor count did not reach $1" 5 monitor_count_is "$1"
}

# A zombie child (exited, not yet waited for) counts as gone.
pid_gone() {
	! kill -0 "$1" 2>/dev/null || grep -q '^State:[[:space:]]*Z' "/proc/$1/status" 2>/dev/null
}

tree_has() {
	"$SHALEC_BIN" query -T | grep -qF -- "$1"
}

focused_has() {
	"$SHALEC_BIN" query -T -n focused | grep -qF -- "$1"
}

tree_lacks() {
	! tree_has "$1"
}

windowed_count_is() {
	[ "$(window_ids_of "$("$SHALEC_BIN" query -T)" | grep -c '^0x')" -eq "$1" ]
}

# keyboard_on <app_id|none>: the only focused window is this one and it is visible, or no window
# has focus.
keyboard_on() {
	state '
got = [(w["app_id"], w["visible"]) for w in windows if w["focused"]]
assert got == ([] if args[0] == "none" else [(args[0], True)]), got' "$1"
}

node_gone() {
	! "$SHALEC_BIN" query -T -n "$1" >/dev/null 2>&1
}

# count_matches <file> <pattern> <n>: the file has exactly n matching lines.
count_matches() {
	[ "$(grep -c -- "$2" "$1")" -eq "$3" ]
}

# focus_valid: the focused monitor has an output, and the keyboard is on a window it shows, or on
# none when it shows none. With no output at all, no window has focus.
focus_valid() {
	state '
mon = s.focused("monitor")
focused = [w for w in windows if w["focused"]]
shown = [w for w in windows if w["visible"] and w["monitor"]["name"] == mon]
if monitors:
    assert mon in [m["name"] for m in monitors], (mon, monitors)
    assert len(focused) == (1 if shown else 0) and all(w in shown for w in focused), (mon, windows)
else:
    assert not focused, focused'
}

# workspaces <lua>: init.lua is only this from now on. The outputs are HEADLESS-1, -2 and so on.
workspaces() {
	mkdir -p "$XDG_CONFIG_HOME/shale"
	printf '%s\n' "$1" >"$XDG_CONFIG_HOME/shale/init.lua"
	kill -USR1 "$SHALE_PID"
	"$SHALEC_BIN" query -T >/dev/null || fail "workspaces: no answer after the reload"
	[ -z "$(config_errors)" ] || fail "workspaces: $(config_errors)"
}

config_errors() {
	state 'print(*s.session["config"]["errors"])'
}

# Headless hotplug: SIGUSR2 adds an output, SIGHUP removes the newest one (src/main.c).
add_monitor() {
	count=$(monitor_count)
	kill -USR2 "$SHALE_PID" || fail "add_monitor: SIGUSR2 failed"
	wait_for_monitor_count $((count + 1)) add_monitor
	wait_until "add_monitor: focus" 3 focus_valid
}

remove_monitor() {
	count=$(monitor_count)
	kill -HUP "$SHALE_PID" || fail "remove_monitor: SIGHUP failed"
	wait_for_monitor_count $((count - 1)) remove_monitor
	wait_until "remove_monitor: focus" 3 focus_valid
}

# Extracts the hex ids of windowed (client != null) leaves from a query -T JSON blob.
# Each chunk split on "{"id": holds only that node's own fields, so the grep cannot
# match a child's "rectangle". Empty receptacles are skipped.
window_ids_of() {
	printf '%s' "$1" | sed 's/{"id":"/\n{"id":"/g' |
		grep '"type":"leaf"' | grep -v '"client":null' |
		sed -n 's/^{"id":"\(0x[0-9a-f]*\)".*/\1/p'
}

# Makes a fresh runtime dir with no user config for one compositor. Sets
# XDG_RUNTIME_DIR, XDG_CONFIG_HOME, SOCKET, SHALE_LOG and SHALE_PID. The
# caller's cleanup trap removes $XDG_RUNTIME_DIR.
shale_env() {
	XDG_RUNTIME_DIR="$(mktemp -d)"
	export XDG_RUNTIME_DIR
	export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
	SOCKET="$XDG_RUNTIME_DIR/shale-stream"
	SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
	SHALE_PID=""
}

# The headless test backend, for env(1): env $HEADLESS_ENV <command>. A variable, not a function:
# a backgrounded function runs in a subshell, so $! would not be the compositor's pid.
# SHALE_CHECK_MODEL=1 aborts shale at the IPC command that breaks the window model.
HEADLESS_ENV="WLR_BACKENDS=headless WLR_RENDERER=gles2 WLR_LIBINPUT_NO_DEVICES=1 SHALE_CHECK_MODEL=1"

# Starts a headless shale as a child of this shell and waits for $SOCKET.
# The log goes to $SHALE_LOG. Sets SHALE_PID. Arguments go to env(1), so
# extra variables come first, then the binary and its arguments:
#   shale_start [VAR=value ...] "$SHALE_BIN" [shale arguments ...]
# If the socket does not appear in 10 s, or shale exits first, it prints the
# log and exits 1.
shale_start() {
	# shellcheck disable=SC2086 # word splitting of the VAR=value list is intended
	env $HEADLESS_ENV "$@" >"$SHALE_LOG" 2>&1 &
	SHALE_PID=$!
	_ss_i=0
	while [ ! -S "$SOCKET" ]; do
		_ss_i=$((_ss_i + 1))
		if [ "$_ss_i" -gt 100 ] || ! kill -0 "$SHALE_PID" 2>/dev/null; then
			fail "shale never created $SOCKET"
			cat "$SHALE_LOG" >&2
			exit 1
		fi
		sleep 0.1
	done
}

# Stops the compositor with `shalec wm -q` and checks how it ended. Fails on
# a timeout (the process is killed), death by signal (status > 128) or a
# non-zero status. On failure the last 50 log lines go to stderr. The caller
# must have started shale as a child of this shell (so `wait` can read the
# status) and should set SHALE_PID="" afterwards.
#   shale_stop_and_check <pid> <log>
# SHALE_EXIT_TIMEOUT (seconds, default 10) bounds the wait.
shale_stop_and_check() {
	_ssc_pid=$1
	_ssc_log=$2
	_ssc_flag="$_ssc_log.timeout"
	_ssc_ok=1

	"$SHALEC_BIN" wm -q >/dev/null 2>&1 || fail "wm -q failed"

	(
		trap 'kill "$s" 2>/dev/null; exit 0' TERM
		sleep "${SHALE_EXIT_TIMEOUT:-10}" &
		s=$!
		wait "$s"
		if kill -0 "$_ssc_pid" 2>/dev/null; then
			: >"$_ssc_flag"
			kill -9 "$_ssc_pid" 2>/dev/null
		fi
	) >/dev/null 2>&1 &
	_ssc_wd=$!
	wait "$_ssc_pid"
	_ssc_status=$?
	kill "$_ssc_wd" 2>/dev/null
	wait "$_ssc_wd" 2>/dev/null

	if [ -e "$_ssc_flag" ]; then
		fail "shale did not exit within ${SHALE_EXIT_TIMEOUT:-10}s after wm -q"
		_ssc_ok=0
	elif [ "$_ssc_status" -gt 128 ]; then
		fail "shale was killed by signal $((_ssc_status - 128))"
		_ssc_ok=0
	elif [ "$_ssc_status" -ne 0 ]; then
		fail "shale exited with status $_ssc_status"
		_ssc_ok=0
	fi
	if [ "$_ssc_ok" -eq 0 ]; then
		echo "--- last 50 lines of $_ssc_log" >&2
		tail -n 50 "$_ssc_log" >&2
	fi
	[ "$_ssc_ok" -eq 1 ]
}

# Ends a test: exits 1 if any check failed, else prints "<name>: all checks passed".
finish() {
	if [ "$FAILURES" -gt 0 ]; then
		echo "$FAILURES failure(s)" >&2
		exit 1
	fi
	echo "$1: all checks passed"
	exit 0
}
