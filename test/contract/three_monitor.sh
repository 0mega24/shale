#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/../support/lib.sh"

shale_env

cleanup() {
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

# shale-dsz.3: startup focus goes to the primary monitor, not the first output that binds.
mkdir -p "$XDG_CONFIG_HOME/shale"
cat >"$XDG_CONFIG_HOME/shale/init.lua" <<'EOF'
config({["monitor.primary"] = {"gone", "HEADLESS-3"}})
workspace("alpha", {"HEADLESS-1"}) workspace("beta", {"HEADLESS-2"})
workspace("gamma", {"HEADLESS-3"}) workspace("gamma-extra", {"HEADLESS-3"})
EOF
shale_start SHALE_HEADLESS_EXTRA_OUTPUTS=2 "$SHALE_BIN"

monitor_count_is 3 || fail "expected 3 headless monitors, got $(monitor_count)"
[ "$(focused monitor)" = HEADLESS-3 ] || fail "startup focus expected primary HEADLESS-3, got '$(focused monitor)'"
"$SHALEC_BIN" monitor -f HEADLESS-1 || fail "monitor -f first failed"
for row in "next HEADLESS-2 beta" "next HEADLESS-3 gamma gamma-extra" "next HEADLESS-1 alpha" "prev HEADLESS-3 gamma gamma-extra"; do
	"$SHALEC_BIN" monitor -f "${row%% *}" || fail "monitor -f ${row%% *} failed"
	out=$(state 'print(s.focused("monitor"), *s.names(s.focused("monitor")))')
	[ "$out" = "${row#* }" ] || fail "monitor -f ${row%% *} expected '${row#* }', got '$out'"
done

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish three_monitor
