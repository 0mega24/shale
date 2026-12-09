#!/bin/sh
# shale-453: a user init.lua that fails at startup is rejected whole. Shale starts on the
# built-in defaults, logs the error and shows it in `wm -d` as config_error.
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

mkdir -p "$XDG_CONFIG_HOME/shale"
printf 'bind("super+F9", "true")\nthis is not lua\n' >"$XDG_CONFIG_HOME/shale/init.lua"
shale_start "$SHALE_BIN"

binds=$("$SHALEC_BIN" wm --binds)
case "$binds" in *super+F9*) fail "a binding of the failed init.lua was applied" ;; esac
case "$binds" in *super+Return*) ;; *) fail "built-in default binding super+Return missing" ;; esac

state=$("$SHALEC_BIN" wm -d)
case "$state" in
	*'"config_error":"'*init.lua:2:*) ;;
	*) fail "wm -d does not show the init.lua:2 config_error" ;;
esac
grep -q 'init.lua:2:' "$SHALE_LOG" || fail "log does not name init.lua:2"

# A good reload clears the error.
printf 'bind("super+F9", "true")\n' >"$XDG_CONFIG_HOME/shale/init.lua"
kill -USR1 "$SHALE_PID"
config_error_null() { "$SHALEC_BIN" wm -d | grep -q '"config_error":null'; }
wait_until "a good reload did not clear config_error" 5 config_error_null

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""
finish contract_startup_config_error
