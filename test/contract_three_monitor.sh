#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

shale_env

cleanup() {
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

# shale-dsz.3: startup focus goes to the primary monitor, not the first output that binds.
mkdir -p "$XDG_CONFIG_HOME/shale"
printf 'config({["monitor.primary"] = "HEADLESS-3"})\n' >"$XDG_CONFIG_HOME/shale/init.lua"
shale_start SHALE_HEADLESS_EXTRA_OUTPUTS=2 "$SHALE_BIN"

out=$("$SHALEC_BIN" query -M)
mon_count=$(printf '%s\n' "$out" | grep -c .)
[ "$mon_count" -eq 3 ] || fail "expected 3 headless monitors, got $mon_count: $out"
third=$(printf '%s\n' "$out" | sed -n 3p)
focused=$("$SHALEC_BIN" query -M -m focused)
[ "$focused" = "$third" ] || fail "startup focus expected primary $third, got '$focused'"
"$SHALEC_BIN" monitor -f "$(printf '%s\n' "$out" | sed -n 1p)" || fail "monitor -f first failed"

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

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish contract_three_monitor
