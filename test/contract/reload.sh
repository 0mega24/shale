# Lua reload subject (shale-43k.8): a reload with a bad binding or keyboard layout fails as a
# whole, keeps the old config, and one config_reload_error event names the bad line.

RELOAD_INIT="$XDG_CONFIG_HOME/shale/init.lua"
RELOAD_EVENTS="$XDG_RUNTIME_DIR/reload-events.out"
mkdir -p "$XDG_CONFIG_HOME/shale"

# Sends SIGUSR1 and waits until shale answers again; the reload runs on its event loop.
reload_and_settle() {
	kill -USR1 "$SHALE_PID"
	"$SHALEC_BIN" query -M >/dev/null || fail "reload: shale stopped answering"
}

printf 'config("easymotion.font", "reload-good")\nbind("super+F9", "true")\n' >"$RELOAD_INIT"
reload_and_settle
i=0
until [ "$("$SHALEC_BIN" config easymotion.font)" = "reload-good" ]; do
	i=$((i + 1))
	[ "$i" -gt 50 ] && { fail "reload: good init.lua not applied"; break; }
	sleep 0.05
done

"$SHALEC_BIN" subscribe config_reload_error >"$RELOAD_EVENTS" 2>&1 &
reload_sub=$!
sleep 0.2

# reload_expect_error <case> <init.lua text> <text the event must contain>
reload_expect_error() {
	before=$(grep -c config_reload_error "$RELOAD_EVENTS")
	printf '%b' "$2" >"$RELOAD_INIT"
	reload_and_settle
	i=0
	while [ "$(grep -c config_reload_error "$RELOAD_EVENTS")" -le "$before" ]; do
		i=$((i + 1))
		[ "$i" -gt 50 ] && { fail "reload: $1: no config_reload_error event"; return; }
		sleep 0.05
	done
	grep config_reload_error "$RELOAD_EVENTS" | tail -n 1 | grep -q "$3" ||
		fail "reload: $1: event does not name '$3': $(tail -n 1 "$RELOAD_EVENTS")"
	out=$("$SHALEC_BIN" config easymotion.font)
	[ "$out" = "reload-good" ] || fail "reload: $1 changed easymotion.font to '$out'"
	"$SHALEC_BIN" wm --binds | grep -q "super+F9" || fail "reload: $1 dropped the old binding"
}

reload_expect_error "bad binding" \
	'config("easymotion.font", "reload-bad")\nbind("super+NotAKey", "true")\n' "init.lua:2"
reload_expect_error "bad keyboard layout" \
	'config("easymotion.font", "reload-bad")\nconfig{["keyboard.layout"] = "nosuchlayout"}\n' \
	"init.lua:2"

kill "$reload_sub" 2>/dev/null
wait "$reload_sub" 2>/dev/null
# An init.lua with no settings drops the Lua-owned state of this subject.
printf -- '-- empty\n' >"$RELOAD_INIT"
reload_and_settle
