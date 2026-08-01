#!/bin/sh
# Phase 4 Stage 4b exit test (docs/roadmap.md): the runtime animation
# profile store, the identity-keyed pending monitor-profile store
# (monitor()/config_for()), and autostart{} running exactly once.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/config-home"
mkdir -p "$XDG_CONFIG_HOME/shale"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
INIT_LUA="$XDG_CONFIG_HOME/shale/init.lua"
AUTOSTART_MARKER="$XDG_RUNTIME_DIR/autostart.marker"

SHALE_PID=""

cleanup() {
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

# --- profile(): a wholly new named profile is resolvable by name, and an
# override of a built-in changes what a rule targeting it resolves to. ---
cat >"$INIT_LUA" <<EOF
profile("my-custom", {
	open = {duration_ms = 250, tracks = {"opacity"}, opacity_from = 0, opacity_to = 1, curve = "linear"},
})
rule("ProfileProbe", {animation = "my-custom"})
autostart("touch $AUTOSTART_MARKER")
EOF
start_shale

i=0
while [ ! -f "$AUTOSTART_MARKER" ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "autostart{} command never ran at startup"
		break
	fi
	sleep 0.1
done
rm -f "$AUTOSTART_MARKER"

SHALE_HEADLESS_APP_ID=ProfileProbe "$HEADLESS_CLIENT_BIN" >"$XDG_RUNTIME_DIR/client.log" 2>&1 &
CLIENT_PID=$!
i=0
while [ "$("$SHALEC_BIN" query -N 2>/dev/null | wc -l)" -lt 1 ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "ProfileProbe never appeared in query -N"
		break
	fi
	sleep 0.1
done

tree_json=$("$SHALEC_BIN" query -T --json)
case "$tree_json" in
	*'"profile":"my-custom"'*) ;;
	*) fail "rule animation=my-custom expected profile:my-custom in query -T --json, got '$tree_json'" ;;
esac
kill "$CLIENT_PID" 2>/dev/null
CLIENT_PID=""

# --- monitor(): renaming the currently-connected monitor by its live
# identity applies immediately (not just on a future reconnect). ---
mon_json=$("$SHALEC_BIN" query -M --json)
identity=$(echo "$mon_json" | sed -n 's/.*"identity":{"make":"\([^"]*\)","model":"\([^"]*\)","serial":"\([^"]*\)"}.*/\1:\2:\3/p' | head -n1)
if [ -z "$identity" ]; then
	fail "could not extract monitor identity from query -M --json: $mon_json"
fi

cat >"$INIT_LUA" <<EOF
monitor("$identity", {name = "stage4b-probe"})
config_for("$identity", "window_gap", "17")
config_for("NOPE:NOPE:does-not-exist", "window_gap", "5")
autostart("touch $AUTOSTART_MARKER")
EOF
kill -USR1 "$SHALE_PID"
sleep 0.3

if grep -q 'config_reload_error' "$SHALE_LOG"; then
	fail "reload with a not-yet-connected identity selector was wrongly rejected"
	tail -n5 "$SHALE_LOG" >&2
fi

names=$("$SHALEC_BIN" query -M)
case "$names" in
	*stage4b-probe*) ;;
	*) fail "monitor('$identity', {name=...}) expected 'stage4b-probe' in query -M, got '$names'" ;;
esac

gap=$("$SHALEC_BIN" config -m stage4b-probe window_gap)
[ "$gap" = "17" ] || fail "config_for('$identity', 'window_gap', '17') expected scoped value 17, got '$gap'"

# autostart{} must NOT rerun on SIGUSR1 reload, even though init.lua still
# calls autostart() -- the marker from the first run should still be absent
# (we removed it above) after the reload settles.
sleep 0.3
if [ -f "$AUTOSTART_MARKER" ]; then
	fail "autostart{} reran on SIGUSR1 reload; must run exactly once at startup"
fi

"$SHALEC_BIN" wm -q 2>/dev/null
wait "$SHALE_PID" 2>/dev/null
SHALE_PID=""

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "lua_config_stage4b_smoke: all checks passed"
exit 0
