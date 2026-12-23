# Lua reload subject (shale-43k.8, shale-5zr): a reload skips a bad item, applies the rest, and one
# config_reload_error event names the bad line. An error in init.lua itself keeps the old config.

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

printf 'config("scratchpad.default", "reload-good")\nbind("super+F9", "true")\n' >"$RELOAD_INIT"
reload_and_settle
config_is() {
	[ "$("$SHALEC_BIN" config "$1")" = "$2" ]
}
wait_until "reload: good init.lua not applied" 5 config_is scratchpad.default reload-good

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

# reload_expect_error <case> <init.lua text> <text the event must contain> [scratchpad.default after]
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
	out=$("$SHALEC_BIN" config scratchpad.default)
	[ "$out" = "${4:-reload-good}" ] || fail "reload: $1: scratchpad.default is '$out'"
	"$SHALEC_BIN" wm --binds | grep -q "super+F9" || fail "reload: $1 dropped the old binding"
	out=$("$SHALEC_BIN" config keyboard.layout)
	[ "$out" = "$reload_layout" ] || fail "reload: $1 changed keyboard.layout to '$out'"
}

reload_rest='config("scratchpad.default", "reload-rest")\nbind("super+F9", "true")\n'
reload_expect_error "bad binding" \
	"${reload_rest}bind(\"super+NotAKey\", \"true\")\n" "init.lua:3" reload-rest
reload_expect_error "bad keyboard layout" \
	"${reload_rest}config{[\"keyboard.layout\"] = \"nosuchlayout\"}\n" "init.lua:3" reload-rest
reload_expect_error "two sections with one first screen" \
	"${reload_rest}workspace(\"dup\", {\"HEADLESS-1\"})\nworkspace(\"dup\", {\"HEADLESS-1\", \"any\"})\n" \
	"two sections start with HEADLESS-1" reload-rest
# The backend takes the outputs as one commit or not at all; the rest of the file still applies.
reload_expect_error "refused output commit" \
	"${reload_rest}for _, id in ipairs(shale.monitors()) do monitor(id, {enabled=false}) end\n" \
	"last enabled output" reload-rest
reload_expect_error "error in init.lua" \
	'config("scratchpad.default", "reload-bad")\nerror("boom")\n' "init.lua:2: boom" reload-rest

# All errors of one load go in one JSON event and in wm -d, also for a client that connects later.
"$SHALEC_BIN" subscribe --json config_reload_error >"$RELOAD_EVENTS.json" 2>&1 &
reload_json_sub=$!
printf '%b' "${reload_rest}config(\"no_such.key\", 1)\nconfig(\"border_width\", \"wide\")\n" >"$RELOAD_INIT"
reload_list='init.lua:3: [^]]*no_such.key[^]]*init.lua:4: [^]]*border_width[^]]*\]'
reload_json_seen() {
	reload_and_settle # repeat until the subscriber is connected
	grep -q "\"error\":\"[^\"]*init.lua:3: .*\"errors\":\[.*$reload_list,\"error_count\":2" "$RELOAD_EVENTS.json"
}
wait_until "reload: the JSON event does not list both errors" 5 reload_json_seen
kill "$reload_json_sub" 2>/dev/null
wait "$reload_json_sub" 2>/dev/null
"$SHALEC_BIN" wm -d | grep -q "\"config_errors\":\[.*$reload_list,\"config_error_count\":2" ||
	fail "reload: wm -d does not list both errors"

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
printf 'config("border_width", "7")\nworkspace("reload-ws", {"any"})\n' >"$RELOAD_INIT"
reload_and_settle
wait_until "reload: border_width from init.lua not applied" 5 config_is border_width 7
"$SHALEC_BIN" query -G | grep -q reload-ws || fail "reload: workspace from init.lua missing"
"$SHALEC_BIN" config window_gap 5 || fail "reload: config window_gap 5 failed"
"$SHALEC_BIN" rule -a ReloadIpcOnly state=floating || fail "reload: rule -a failed"
printf -- '-- empty\n' >"$RELOAD_INIT"
reload_and_settle
wait_until "reload: dropped border_width did not return to its default" 5 config_is border_width 2
"$SHALEC_BIN" query -G | grep -q reload-ws && fail "reload: dropped workspace survived"
config_is window_gap 5 || fail "reload: IPC-set window_gap did not survive"
"$SHALEC_BIN" rule -l | grep -q ReloadIpcOnly || fail "reload: IPC rule did not survive"
# A restart drops IPC-only state.
"$SHALEC_BIN" wm -r || fail "reload: wm -r failed"
config_is window_gap 0 || fail "reload: wm -r kept the IPC-set window_gap"
"$SHALEC_BIN" rule -l | grep -q ReloadIpcOnly && fail "reload: wm -r kept the IPC rule"
