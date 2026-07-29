#!/bin/sh
# Phase 4 Stage 4a exit test (docs/roadmap.md): the Lua config core, driven
# over the real IPC socket against a real headless shale, covering the PRD
# acceptance criteria plan-lua-config-core.md lists for test/contract/
# lua_config.sh: built-in default with no init.lua, a custom init.lua
# applying at startup, SIGUSR1 picking up an edit, a shalec-set bind
# surviving reload, and a broken init.lua being rejected atomically with
# config_reload_error.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/config-home"
mkdir -p "$XDG_CONFIG_HOME/shale"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
SUB_OUT="$XDG_RUNTIME_DIR/subscribe.out"
INIT_LUA="$XDG_CONFIG_HOME/shale/init.lua"

SHALE_PID=""
SUB_PID=""

cleanup() {
	[ -n "$SUB_PID" ] && kill "$SUB_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

start_shale() {
	WLR_BACKENDS=headless WLR_RENDERER=gles2 WLR_LIBINPUT_NO_DEVICES=1 \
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
}

# 1. No init.lua present: the built-in default applies at startup.
start_shale
out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+Return -- /bin/sh -c foot"*) ;;
	*) fail "no-init.lua default expected super+Return -- foot, got '$out'" ;;
esac
case "$out" in
	*"super+h -- /bin/sh -c shalec node -f west"*) ;;
	*) fail "no-init.lua default expected super+h focus-west bind, got '$out'" ;;
esac
"$SHALEC_BIN" wm -q 2>/dev/null
wait "$SHALE_PID" 2>/dev/null
SHALE_PID=""

# 2. A custom init.lua applies at startup (bind/rule/config/config_for),
# visible through wm --binds, rule -l, and config.
cat >"$INIT_LUA" <<'EOF'
bind("super+t", "true")
rule("Alacritty", {state = "floating", opacity = "0.9"})
config("border_width", "9")
config{window_gap = 12}
config_for("focused", "border_width", "3")
EOF
start_shale

out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+t -- /bin/sh -c true"*) ;;
	*) fail "custom init.lua bind() not visible in wm --binds, got '$out'" ;;
esac

out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*"Alacritty"*) ;;
	*) fail "custom init.lua rule() not visible in rule -l, got '$out'" ;;
esac
case "$out" in
	*"state=floating"*) ;;
	*) fail "custom init.lua rule() missing state=floating, got '$out'" ;;
esac
case "$out" in
	*"opacity=0.9"*) ;;
	*) fail "custom init.lua rule() missing opacity=0.9, got '$out'" ;;
esac

out=$("$SHALEC_BIN" config window_gap)
[ "$out" = "12" ] || fail "custom init.lua config{} window_gap expected '12', got '$out'"

out=$("$SHALEC_BIN" config -m focused border_width)
[ "$out" = "3" ] || fail "custom init.lua config_for('focused', ...) expected border_width '3', got '$out'"

# 3. A bind set live through shalec survives a Lua reload; editing
# init.lua and sending SIGUSR1 applies the change and drops the removed
# Lua-owned bind, without touching the shalec-set one.
"$SHALEC_BIN" wm --bind "super+z" -- sh -c 'true' || fail "wm --bind super+z failed"

cat >"$INIT_LUA" <<'EOF'
bind("super+t", "true")
config("border_width", "20")
EOF
kill -USR1 "$SHALE_PID"
sleep 0.3

out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+z"*) ;;
	*) fail "SIGUSR1 reload dropped the shalec-owned super+z bind, got '$out'" ;;
esac
case "$out" in
	*"super+t"*) ;;
	*) fail "SIGUSR1 reload lost the still-present Lua bind super+t, got '$out'" ;;
esac

out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*"Alacritty"*) fail "SIGUSR1 reload should have cleared the dropped Lua rule, got '$out'" ;;
	*) ;;
esac

out=$("$SHALEC_BIN" config border_width)
[ "$out" = "20" ] || fail "SIGUSR1 reload expected border_width '20', got '$out'"

# 4. A syntactically broken init.lua is rejected atomically: previous
# state is untouched, config_reload_error fires, and the socket stays up.
"$SHALEC_BIN" subscribe config_reload_error >"$SUB_OUT" 2>&1 &
SUB_PID=$!
sleep 0.3

before_binds=$("$SHALEC_BIN" wm --binds)
before_border=$("$SHALEC_BIN" config border_width)

cat >"$INIT_LUA" <<'EOF'
bind("super+t" -- unbalanced paren, syntax error
EOF
kill -USR1 "$SHALE_PID"
sleep 0.3

after_binds=$("$SHALEC_BIN" wm --binds)
after_border=$("$SHALEC_BIN" config border_width)
[ "$before_binds" = "$after_binds" ] || fail "broken init.lua reload changed wm --binds"
[ "$before_border" = "$after_border" ] || fail "broken init.lua reload changed config border_width"

if ! grep -q 'config_reload_error' "$SUB_OUT"; then
	fail "broken init.lua reload never emitted config_reload_error"
	cat "$SUB_OUT" >&2
fi

kill "$SUB_PID" 2>/dev/null
SUB_PID=""

"$SHALEC_BIN" query -M >/dev/null || fail "server unresponsive after broken init.lua reload"

"$SHALEC_BIN" wm -q 2>/dev/null
wait "$SHALE_PID" 2>/dev/null
SHALE_PID=""

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "lua_config_smoke: all checks passed"
exit 0
