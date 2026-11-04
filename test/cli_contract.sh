#!/bin/sh
# CLI contract: help/version succeed, malformed invocations fail with 2.
set -u
fail() { echo "FAIL: $*"; exit 1; }
expect() { # expect STATUS DESCRIPTION -- COMMAND...
	want=$1; what=$2; shift 3
	"$@" >/dev/null 2>&1
	got=$?
	[ "$got" = "$want" ] || fail "$what: expected exit $want, got $got"
}
expect 0 "shale --help" -- "$SHALE_BIN" --help
expect 0 "shale -h" -- "$SHALE_BIN" -h
expect 0 "shale --version" -- "$SHALE_BIN" --version
expect 2 "shale unknown option" -- "$SHALE_BIN" --no-such-option
expect 2 "shale extra argument" -- "$SHALE_BIN" stray
expect 0 "shalec --help" -- "$SHALEC_BIN" --help
expect 0 "shalec --version" -- "$SHALEC_BIN" --version
expect 2 "shalec without subject" -- "$SHALEC_BIN"
"$SHALE_BIN" --version | grep -Eq '^shale [0-9]+\.[0-9]+\.[0-9]+ \(wlroots ' ||
	fail "shale --version output"
"$SHALEC_BIN" --version | grep -Eq '^shalec [0-9]+\.[0-9]+\.[0-9]+$' ||
	fail "shalec --version output"
"$SHALE_BIN" --help | grep -q -- '--version' || fail "shale --help lists --version"
"$SHALE_BIN" stray 2>&1 >/dev/null | grep -q "unexpected argument 'stray'" ||
	fail "shale names the stray argument on stderr"
echo "cli contract OK"
