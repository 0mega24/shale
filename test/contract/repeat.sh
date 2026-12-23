# Binding repeat subject (shale-43k.6): per-binding repeat inherits the global bindings.repeat_*
# values at fire time, a binding can override one or both or disable repeat, a bad Lua option is
# skipped and its binding stays, and any key release, Escape or a session lock ends a held repeat.
# The virtual keyboard sends no key repeat of its own, so each extra line is a compositor repeat.

REPEAT_OUT="$XDG_RUNTIME_DIR/repeat.out"
REPEAT_INIT="$XDG_CONFIG_HOME/shale/init.lua"
mkdir -p "$XDG_CONFIG_HOME/shale"
# evdev codes for the "us" keymap of the input driver
KEY_ESC=1
KEY_F8=66
KEY_F9=67
KEY_F10=68

repeat_count() {
	if [ -f "$REPEAT_OUT" ]; then grep -c . "$REPEAT_OUT"; else echo 0; fi
}

count_at_least() {
	[ "$(repeat_count)" -ge "$1" ]
}

# hold <evdev key> <seconds> [lines to send while held]: presses, waits, sends the extra lines,
# waits again and releases.
hold() {
	{
		echo "key $1 1"
		sleep "$2"
		[ -n "${3:-}" ] && printf '%b' "$3" && sleep "$2"
		echo "key $1 0"
		echo quit
	} | "$INPUT_DRIVER_BIN" >/dev/null || fail "repeat: input driver failed"
}

# expect_fires <case> <key> <min> <max>: one 0.6 s hold fires between min and max times, and
# nothing fires after the release.
expect_fires() {
	rm -f "$REPEAT_OUT"
	hold "$2" 0.6
	wait_until "repeat: $1: fired fewer than $3 times" 5 count_at_least "$3" || return
	sleep 0.3 # shells that started before the release write their line
	n=$(repeat_count)
	sleep 0.3 # the repeat interval is 50 ms: a missed cancel fires in this time
	after=$(repeat_count)
	[ "$after" -eq "$n" ] || fail "repeat: $1: fired after the release ($n -> $after)"
	[ "$n" -le "$4" ] || fail "repeat: $1: fired $n times, at most $4 expected"
}

mark="echo . >>$REPEAT_OUT"
"$SHALEC_BIN" wm --bind F9 -- sh -c "$mark" || fail "repeat: wm --bind F9 failed"

# The global default is zero: one press fires once.
expect_fires "global default" "$KEY_F9" 1 1

# A local delay and interval enable repeat for this binding only.
"$SHALEC_BIN" wm --bind F9 --repeat-delay 50 --repeat-interval 50 -- sh -c "$mark" ||
	fail "repeat: wm --bind --repeat-delay failed"
expect_fires "local override" "$KEY_F9" 4 20
"$SHALEC_BIN" wm -d | grep -q '"combo":"F9","command":\["sh","-c","[^"]*"\],"repeat_delay_ms":50,"repeat_interval_ms":50' ||
	fail "repeat: wm -d does not show the local repeat fields"

# A local interval alone inherits the global delay when the key fires.
"$SHALEC_BIN" wm --bind F9 --repeat-interval 50 -- sh -c "$mark" ||
	fail "repeat: wm --bind --repeat-interval failed"
expect_fires "partial override, global off" "$KEY_F9" 1 1
"$SHALEC_BIN" config bindings.repeat_delay_ms 50 || fail "repeat: config repeat_delay_ms failed"
"$SHALEC_BIN" config bindings.repeat_interval_ms 1000 || fail "repeat: config interval failed"
expect_fires "partial override, global on" "$KEY_F9" 4 20

# A local zero disables repeat while the global one is on.
"$SHALEC_BIN" wm --bind F9 --repeat-delay 0 -- sh -c "$mark" || fail "repeat: --repeat-delay 0 failed"
expect_fires "local disable" "$KEY_F9" 1 1
"$SHALEC_BIN" config bindings.repeat_interval_ms 50 || fail "repeat: config interval failed"
expect_fail "repeat: negative --repeat-delay" \
	"$SHALEC_BIN" wm --bind F9 --repeat-delay -1 -- sh -c "$mark"

# Lua: the same fields, repeats=false, and a bad option that costs only itself.
reload_and_wait_bind() {
	printf '%b' "$1" >"$REPEAT_INIT"
	kill -USR1 "$SHALE_PID"
	"$SHALEC_BIN" query -M >/dev/null || fail "repeat: shale stopped answering"
}
reload_and_wait_bind "bind(\"F10\", \"$mark\", {repeats=false})\n"
f10_bound() {
	"$SHALEC_BIN" wm --binds | grep -q '"keys":"F10"'
}
wait_until "repeat: lua bind F10 not applied" 5 f10_bound
expect_fires "lua repeats=false" "$KEY_F10" 1 1
reload_and_wait_bind "bind(\"F10\", \"$mark\", {repeat_interval_ms=50})\n"
expect_fires "lua inherits global delay" "$KEY_F10" 4 20
bad_index=1
for bad in '{repeat_delay_ms=-1}' '{repeat_interval_ms="x"}' '{repeats="no"}' '{["repeat"]=false}' '{repeat_dealy_ms=5}' \
	'{repeat_delay_ms=1.5}' '"fast"'; do
	reload_and_wait_bind "bind(\"F10\", \"echo $bad_index\", $bad)\n"
	f10_has_command() {
		"$SHALEC_BIN" wm --binds | grep -qF "{\"keys\":\"F10\",\"command\":\"/bin/sh -c echo $bad_index\"}"
	}
	wait_until "repeat: lua $bad cost the binding" 5 f10_has_command
	"$SHALEC_BIN" wm -d | grep -q '"config_error_count":1' || fail "repeat: lua $bad was not reported"
	bad_index=$((bad_index + 1))
done
printf -- '-- empty\n' >"$REPEAT_INIT"
kill -USR1 "$SHALE_PID"
"$SHALEC_BIN" query -M >/dev/null || true

# held_stops <case> <hold key> <lines sent while held>: the held key repeats, the lines end it.
held_stops() {
	rm -f "$REPEAT_OUT"
	snap="$XDG_RUNTIME_DIR/repeat-snap.count"
	rm -f "$snap"
	{
		echo "key $2 1"
		sleep 0.4
		printf '%b' "$3"
		sleep 0.3 # the driver sends the lines above; shells that run already write their line
		repeat_count >"$snap"
		sleep 0.4
		echo "key $2 0"
		echo quit
	} | "$INPUT_DRIVER_BIN" >/dev/null || fail "repeat: $1: input driver failed"
	n=$(cat "$snap" 2>/dev/null || echo 0)
	[ "$n" -ge 2 ] || fail "repeat: $1: the held key did not repeat ($n)"
	# One line can still come late on a loaded machine; a missed cancel adds about 8 lines in 0.4 s.
	[ "$(repeat_count)" -le $((n + 1)) ] || fail "repeat: $1: kept repeating ($n -> $(repeat_count))"
}

# The F8 table must outlive the waits of the chain entry case.
"$SHALEC_BIN" config bindings.chain_timeout_ms 5000 || fail "repeat: config chain_timeout_ms failed"
# Any key release ends a held repeat: here F8 enters a locked table while F9 repeats.
"$SHALEC_BIN" wm --bind F9 -- sh -c "$mark" || fail "repeat: wm --bind F9 failed"
"$SHALEC_BIN" wm --bind "F8:F10" --repeat-delay 50 -- sh -c "$mark" || fail "repeat: F8:F10 failed"
held_stops "chain entry" "$KEY_F9" "key $KEY_F8 1\nkey $KEY_F8 0\n"

# Escape inside the locked table ends a held table key. F8 is still in the table from above.
held_stops "escape" "$KEY_F10" "key $KEY_ESC 1\nkey $KEY_ESC 0\n"

# A session lock ends a held repeat. The lock outlives its client, so this case runs last.
rm -f "$REPEAT_OUT"
REPEAT_LOCK_LOG="$XDG_RUNTIME_DIR/repeat-lock.log"
{
	echo "key $KEY_F9 1"
	sleep 0.3
	mkfifo "$XDG_RUNTIME_DIR/repeat-lock.in"
	"$WAYLAND_CLIENT_BIN" <>"$XDG_RUNTIME_DIR/repeat-lock.in" >"$REPEAT_LOCK_LOG" 2>&1 &
	echo "$!" >"$XDG_RUNTIME_DIR/repeat-lock.pid"
	echo lock >"$XDG_RUNTIME_DIR/repeat-lock.in"
	wait_until "repeat: lock: client never locked" 5 grep -q locked "$REPEAT_LOCK_LOG"
	sleep 0.3 # shells that started before the lock write their line
	repeat_count >"$XDG_RUNTIME_DIR/repeat-locked.count"
	sleep 0.4
	echo "key $KEY_F9 0"
	echo quit
} | "$INPUT_DRIVER_BIN" >/dev/null || fail "repeat: input driver failed"
locked_n=$(cat "$XDG_RUNTIME_DIR/repeat-locked.count" 2>/dev/null || echo 0)
[ "$locked_n" -ge 2 ] || fail "repeat: lock: F9 did not repeat before the lock ($locked_n)"
# One line can still come late on a loaded machine.
[ "$(repeat_count)" -le $((locked_n + 1)) ] || fail "repeat: lock: F9 repeated while locked"
kill "$(cat "$XDG_RUNTIME_DIR/repeat-lock.pid")" 2>/dev/null || true
