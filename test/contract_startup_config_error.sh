#!/bin/sh
# shale-453, shale-5zr: a user init.lua that does not parse gives a session with the built-in
# binds. With a bad item in it, the rest applies. The log and `wm -d` show each error.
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
# The sleep is a child that must not outlive shale, not a wait.
CHILD="$XDG_RUNTIME_DIR/child"
shale_start "$SHALE_BIN" -s "sleep 30 & echo \$! >'$CHILD'"
wait_until "the startup command did not run" 10 test -s "$CHILD"

binds=$("$SHALEC_BIN" wm --binds)
case "$binds" in *super+F9*) fail "a binding of the failed init.lua was applied" ;; esac
case "$binds" in *super+Return*) ;; *) fail "built-in default binding super+Return missing" ;; esac

state=$("$SHALEC_BIN" wm -d)
case "$state" in
	*'"config_error":"'*init.lua:2:*) ;;
	*) fail "wm -d does not show the init.lua:2 config_error" ;;
esac
grep -q 'init.lua:2:' "$SHALE_LOG" || fail "log does not name init.lua:2"

# A new start with an unknown key, a bad value and a broken module: everything else is there.
shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""
wait_until "the child of the startup command outlived shale" 10 pid_gone "$(cat "$CHILD")"
printf 'this is not lua\n' >"$XDG_CONFIG_HOME/shale/broken.lua"
cat >"$XDG_CONFIG_HOME/shale/init.lua" <<-EOF
	config("no_such.key", 1)
	config{border_width = "wide", window_gap = 7}
	require("broken").setup()
	bind("super+F9", "true")
	rule("startup-rule", {state="floating"})
	monitor("A:B:C", {name="startup"})
	autostart("touch $XDG_RUNTIME_DIR/autostarted")
EOF
shale_start "$SHALE_BIN"
binds=$("$SHALEC_BIN" wm --binds)
case "$binds" in *super+F9*) ;; *) fail "bad items cost the binds of init.lua" ;; esac
case "$binds" in *super+Return*) fail "the built-in binds replaced init.lua" ;; esac
[ "$("$SHALEC_BIN" config window_gap)" = 7 ] || fail "bad items cost the good config key"
"$SHALEC_BIN" rule -l | grep -q startup-rule || fail "bad items cost the rule"
wait_until "bad items cost the autostart" 5 test -e "$XDG_RUNTIME_DIR/autostarted"
state=$("$SHALEC_BIN" wm -d)
case "$state" in
	*'"config_errors":['*init.lua:1:*no_such.key*init.lua:2:*border_width*broken.lua:1:*'"config_error_count":3'*) ;;
	*) fail "wm -d does not list the three errors: $state" ;;
esac

# A good reload clears the error.
printf 'bind("super+F9", "true")\n' >"$XDG_CONFIG_HOME/shale/init.lua"
kill -USR1 "$SHALE_PID"
config_error_null() { "$SHALEC_BIN" wm -d | grep -q '"config_error":null'; }
wait_until "a good reload did not clear config_error" 5 config_error_null

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""
finish contract_startup_config_error
