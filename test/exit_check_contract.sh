#!/bin/sh
# Meta-test: shale_stop_and_check (test/contract/lib.sh) must fail when the
# compositor dies by signal or never exits, and must pass on a clean quit.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
FAILURES=0
. "$SCRIPT_DIR/contract/lib.sh"

# Own failure counter: lib.sh's fail() is expected to fire in the cases below.
META_FAILURES=0
meta_fail() {
	echo "META-FAIL: $1" >&2
	META_FAILURES=$((META_FAILURES + 1))
}

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
ERR="$XDG_RUNTIME_DIR/helper.err"
SHALE_PID=""

cleanup() {
	[ -n "$SHALE_PID" ] && kill -9 "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

# $1: SHALE_BIN to run, $2: expected outcome (pass|fail), $3: expected stderr text
run_case() {
	bin=$1
	want=$2
	text=$3
	FAILURES=0
	rm -f "$SOCKET" "$SHALE_LOG.timeout"
	WLR_BACKENDS=headless WLR_RENDERER=gles2 WLR_LIBINPUT_NO_DEVICES=1 \
		"$bin" >"$SHALE_LOG" 2>&1 &
	SHALE_PID=$!
	i=0
	while [ ! -S "$SOCKET" ]; do
		i=$((i + 1))
		if [ "$i" -gt 100 ]; then
			meta_fail "shale never created $SOCKET"
			cat "$SHALE_LOG" >&2
			return
		fi
		sleep 0.1
	done
	shale_stop_and_check "$SHALE_PID" "$SHALE_LOG" 2>"$ERR"
	rc=$?
	SHALE_PID=""
	if [ "$want" = pass ]; then
		[ "$rc" -eq 0 ] && [ "$FAILURES" -eq 0 ] ||
			meta_fail "clean quit was reported as failure: $(cat "$ERR")"
	else
		[ "$rc" -ne 0 ] && [ "$FAILURES" -gt 0 ] ||
			meta_fail "helper did not fail for: $text"
		grep -q "$text" "$ERR" ||
			meta_fail "helper stderr lacks '$text': $(cat "$ERR")"
		grep -q 'last 50 lines' "$ERR" ||
			meta_fail "helper did not print the shale log tail"
	fi
}

export REAL_SHALE_BIN="$SHALE_BIN"
FIXTURE="$SCRIPT_DIR/fixtures/exit_fixture.sh"

run_case "$SHALE_BIN" pass ""
EXIT_FIXTURE_MODE=abort run_case "$FIXTURE" fail "killed by signal 6"
SHALE_EXIT_TIMEOUT=2 EXIT_FIXTURE_MODE=hang run_case "$FIXTURE" fail "did not exit"

if [ "$META_FAILURES" -gt 0 ]; then
	echo "$META_FAILURES meta failure(s)" >&2
	exit 1
fi
echo "exit_check_contract: all checks passed"
exit 0
