#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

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

SHALE_HEADLESS_EXTRA_OUTPUTS=2 WLR_BACKENDS=headless WLR_RENDERER=gles2 WLR_LIBINPUT_NO_DEVICES=1 \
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

out=$("$SHALEC_BIN" query -M)
mon_count=$(printf '%s\n' "$out" | grep -c .)
[ "$mon_count" -eq 3 ] || fail "expected 3 headless monitors, got $mon_count: $out"

"$SHALEC_BIN" desktop -n alpha || fail "desktop -n alpha on first monitor failed"
"$SHALEC_BIN" monitor -f next || fail "monitor -f next to second monitor failed"
"$SHALEC_BIN" desktop -n beta || fail "desktop -n beta on second monitor failed"
"$SHALEC_BIN" monitor -f next || fail "monitor -f next to third monitor failed"
"$SHALEC_BIN" desktop -n gamma || fail "desktop -n gamma on third monitor failed"
"$SHALEC_BIN" monitor -a gamma-extra || fail "monitor -a gamma-extra on third monitor failed"

out=$("$SHALEC_BIN" query -m focused -D)
[ "$out" = "gamma
gamma-extra" ] || fail "third monitor desktop ring expected gamma/gamma-extra, got '$out'"
out=$("$SHALEC_BIN" query -m prev -D)
[ "$out" = "beta" ] || fail "second monitor desktop ring expected beta, got '$out'"
out=$("$SHALEC_BIN" query -m next -D)
[ "$out" = "alpha" ] || fail "wrapped first monitor desktop ring expected alpha, got '$out'"

"$SHALEC_BIN" wm -q || fail "wm -q failed in three-monitor smoke"
i=0
while kill -0 "$SHALE_PID" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "three-monitor shale did not exit after wm -q"
		break
	fi
	sleep 0.1
done
SHALE_PID=""

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "contract_three_monitor: all checks passed"
exit 0
