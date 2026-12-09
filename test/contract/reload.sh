# Lua reload subject (shale-43k.8): a reload with a bad binding or keyboard layout fails as a
# whole, keeps the old config, and one config_reload_error event names the bad line.

RELOAD_INIT="$XDG_CONFIG_HOME/shale/init.lua"
RELOAD_EVENTS="$XDG_RUNTIME_DIR/reload-events.out"
mkdir -p "$XDG_CONFIG_HOME/shale"

count_above() {
	[ "$(grep -c config_reload_error "$1")" -gt "$2" ]
}

# Sends SIGUSR1 and waits until shale answers again; the reload runs on its event loop.
reload_and_settle() {
	kill -USR1 "$SHALE_PID"
	"$SHALEC_BIN" query -M >/dev/null || fail "reload: shale stopped answering"
}

printf 'config("easymotion.font", "reload-good")\nbind("super+F9", "true")\n' >"$RELOAD_INIT"
reload_and_settle
config_is() {
	[ "$("$SHALEC_BIN" config "$1")" = "$2" ]
}
wait_until "reload: good init.lua not applied" 5 config_is easymotion.font reload-good

"$SHALEC_BIN" subscribe config_reload_error >"$RELOAD_EVENTS" 2>&1 &
reload_sub=$!
# Warm up: repeat a bad reload until the subscriber reports one, so it is surely connected.
i=0
until grep -q config_reload_error "$RELOAD_EVENTS"; do
	printf 'bind("super+NotAKey", "true")\n' >"$RELOAD_INIT"
	reload_and_settle
	sleep 0.1 # retry pacing: each pass sends one more reload until the subscriber is connected
	i=$((i + 1))
	[ "$i" -gt 30 ] && { fail "reload: subscriber never saw a config_reload_error"; break; }
done
reload_layout=$("$SHALEC_BIN" config keyboard.layout)

# reload_expect_error <case> <init.lua text> <text the event must contain>
reload_expect_error() {
	before=$(grep -c config_reload_error "$RELOAD_EVENTS")
	printf '%b' "$2" >"$RELOAD_INIT"
	reload_and_settle
	wait_until "reload: $1: no config_reload_error event" 5 count_above "$RELOAD_EVENTS" "$before" || return
	# A duplicate event would arrive late, so wait out its time before counting exactly one.
	sleep 0.2
	[ "$(grep -c config_reload_error "$RELOAD_EVENTS")" -eq $((before + 1)) ] ||
		fail "reload: $1: expected one config_reload_error event"
	grep config_reload_error "$RELOAD_EVENTS" | tail -n 1 | grep -q "$3" ||
		fail "reload: $1: event does not name '$3': $(tail -n 1 "$RELOAD_EVENTS")"
	out=$("$SHALEC_BIN" config easymotion.font)
	[ "$out" = "reload-good" ] || fail "reload: $1 changed easymotion.font to '$out'"
	"$SHALEC_BIN" wm --binds | grep -q "super+F9" || fail "reload: $1 dropped the old binding"
	out=$("$SHALEC_BIN" config keyboard.layout)
	[ "$out" = "$reload_layout" ] || fail "reload: $1 changed keyboard.layout to '$out'"
}

reload_expect_error "bad binding" \
	'config("easymotion.font", "reload-bad")\nbind("super+NotAKey", "true")\n' "init.lua:2"
reload_expect_error "bad keyboard layout" \
	'config("easymotion.font", "reload-bad")\nconfig{["keyboard.layout"] = "nosuchlayout"}\n' \
	"init.lua:2"
reload_expect_error "role name on two identities" \
	'config("easymotion.font", "reload-bad")\nrole("dup-role", {identity="AUO:B140HAN:0"})\nrole("dup-role", {identity="AUO:B140HAN:1"})\n' \
	"already bound"

# A valid keyboard set applies whole, whatever the key order. From ru + phonetic (set over IPC),
# layout fr comes first: fr + phonetic does not compile, fr + "" does.
"$SHALEC_BIN" config keyboard.layout ru || fail "reload: config keyboard.layout ru failed"
"$SHALEC_BIN" config keyboard.variant phonetic || fail "reload: config keyboard.variant failed"
printf 'config("keyboard.layout", "fr")\nconfig("keyboard.variant", "")\n' >"$RELOAD_INIT"
reload_and_settle
wait_until "reload: keyboard.variant not applied" 5 config_is keyboard.variant ""
out=$("$SHALEC_BIN" config keyboard.layout)
[ "$out" = "fr" ] || fail "reload: keyboard.layout dropped by key order: '$out'"

kill "$reload_sub" 2>/dev/null
wait "$reload_sub" 2>/dev/null
# An init.lua with no settings drops the Lua-owned state of this subject.
printf -- '-- empty\n' >"$RELOAD_INIT"
reload_and_settle
"$SHALEC_BIN" config keyboard.variant "" >/dev/null
"$SHALEC_BIN" config keyboard.layout "" >/dev/null

# Ownership (shale-43k.2): a reload replaces Lua-owned entries and keeps IPC-owned ones.
printf 'config("border_width", "7")\nrole("reload-role", {identity="AUO:B140HAN:0"})\n' >"$RELOAD_INIT"
reload_and_settle
wait_until "reload: border_width from init.lua not applied" 5 config_is border_width 7
"$SHALEC_BIN" query -R | grep -q reload-role || fail "reload: role from init.lua missing"
"$SHALEC_BIN" config window_gap 5 || fail "reload: config window_gap 5 failed"
"$SHALEC_BIN" rule -a ReloadIpcOnly state=floating || fail "reload: rule -a failed"
printf -- '-- empty\n' >"$RELOAD_INIT"
reload_and_settle
wait_until "reload: dropped border_width did not return to its default" 5 config_is border_width 2
"$SHALEC_BIN" query -R | grep -q reload-role && fail "reload: dropped role survived"
config_is window_gap 5 || fail "reload: IPC-set window_gap did not survive"
"$SHALEC_BIN" rule -l | grep -q ReloadIpcOnly || fail "reload: IPC rule did not survive"
# A restart drops IPC-only state.
"$SHALEC_BIN" wm -r || fail "reload: wm -r failed"
config_is window_gap 0 || fail "reload: wm -r kept the IPC-set window_gap"
"$SHALEC_BIN" rule -l | grep -q ReloadIpcOnly && fail "reload: wm -r kept the IPC rule"
