#!/bin/sh
# xwayland.enabled false then true must make DISPLAY current again: in shale's
# environment (seen by spawned programs) and in the session environment import. A reload does the same.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

shale_env
IMPORT_LOG="$XDG_RUNTIME_DIR/import.log"
SPAWN_LOG="$XDG_RUNTIME_DIR/spawn.log"

cleanup() {
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

# A stand-in for the D-Bus import: it logs the DISPLAY it was started with.
mkdir -p "$XDG_RUNTIME_DIR/bin"
printf '#!/bin/sh\necho "DISPLAY=${DISPLAY:-}" >>"%s"\n' "$IMPORT_LOG" \
	>"$XDG_RUNTIME_DIR/bin/dbus-update-activation-environment"
# This shale runs as a session: it must not reach the real user manager.
printf '#!/bin/sh\n' >"$XDG_RUNTIME_DIR/bin/systemctl"
chmod +x "$XDG_RUNTIME_DIR/bin/dbus-update-activation-environment" "$XDG_RUNTIME_DIR/bin/systemctl"

# shellcheck disable=SC2016 # the inner shell expands $$: the import runs only for the launcher's pid
shale_start PATH="$XDG_RUNTIME_DIR/bin:$PATH" sh -c 'SHALE_SESSION=$$ exec "$0"' "$SHALE_BIN"

# imports_at_least <count>: at start the IPC socket is there before both imports have run.
imports_at_least() {
	[ "$(grep -c . "$IMPORT_LOG" 2>/dev/null)" -ge "$1" ]
}
# One import when DISPLAY is set and one when the session is ready.
wait_until "first start: fewer than two imports" 5 imports_at_least 2

display=$(sed -n 's/^DISPLAY=\(:[0-9]*\)$/\1/p' "$IMPORT_LOG" | head -n1)
[ -n "$display" ] || fail "first start: import did not see DISPLAY ($(cat "$IMPORT_LOG"))"
start_imports=$(grep -c "^DISPLAY=$display\$" "$IMPORT_LOG")

"$SHALEC_BIN" config xwayland.enabled false || fail "config xwayland.enabled false failed"
"$SHALEC_BIN" config xwayland.enabled true || fail "config xwayland.enabled true failed"

wait_until "re-enable: no import" 5 imports_at_least $((start_imports + 1))
imports=$(grep -c "^DISPLAY=$display\$" "$IMPORT_LOG")
[ "$imports" -eq $((start_imports + 1)) ] || fail "re-enable: expected one more import with $display, got: $(cat "$IMPORT_LOG")"

"$SHALEC_BIN" config scratchpad.spawn_command "echo \"DISPLAY=\${DISPLAY:-}\" >'$SPAWN_LOG'" ||
	fail "set scratchpad.spawn_command failed"
"$SHALEC_BIN" scratchpad toggle || fail "scratchpad toggle failed"
wait_until "spawned program wrote no DISPLAY" 5 grep -q . "$SPAWN_LOG"
grep -qx "DISPLAY=$display" "$SPAWN_LOG" || fail "spawned program saw: $(cat "$SPAWN_LOG")"

# reload_and_spawn <init.lua line> <wanted DISPLAY>: a program started after the reload sees it.
reload_and_spawn() {
	rm -f "$SPAWN_LOG"
	mkdir -p "$XDG_CONFIG_HOME/shale"
	printf '%s\nconfig("scratchpad.profile_%s", [[echo "DISPLAY=${DISPLAY:-}" >%s]])\n' "$1" "$3" "$SPAWN_LOG" \
		>"$XDG_CONFIG_HOME/shale/init.lua"
	kill -USR1 "$SHALE_PID"
	"$SHALEC_BIN" query -M >/dev/null || fail "reload: shale stopped answering"
	"$SHALEC_BIN" scratchpad toggle "$3" || fail "scratchpad toggle $3 failed"
	wait_until "reload with '$1': no program" 5 grep -q . "$SPAWN_LOG"
	grep -qx "DISPLAY=$2" "$SPAWN_LOG" || fail "reload with '$1': program saw $(cat "$SPAWN_LOG")"
}
reload_and_spawn 'config("xwayland.enabled", false)' "" off
reload_and_spawn "" "$display" on

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish contract_xwayland_toggle
