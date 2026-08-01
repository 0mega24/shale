#!/bin/sh
# Phase 4 Stage 4c exit test (docs/roadmap.md): idle{} timeout/action chain
# -- dim on the first timeout (emitting idle_state), then a later timeout's
# escalation action (an arbitrary command through the shared spawn helper),
# in order, both measured from the same idle-clock start. The
# input-activity-returns-to-active path has no synthetic input device
# available in this headless harness (WLR_LIBINPUT_NO_DEVICES=1) and isn't
# covered here.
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
LOCK_MARKER="$XDG_RUNTIME_DIR/lock.marker"

SHALE_PID=""
SUB_PID=""

cleanup() {
	[ -n "$SUB_PID" ] && kill "$SUB_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

cat >"$INIT_LUA" <<EOF
idle{
	{timeout_ms = 200, action = "dim"},
	{timeout_ms = 400, action = "touch $LOCK_MARKER"},
}
EOF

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

"$SHALEC_BIN" subscribe idle_state >"$SUB_OUT" 2>&1 &
SUB_PID=$!
sleep 0.2

# entry[0] (dim) then entry[1] (the lock command) should both fire in order.
i=0
while [ "$(wc -l <"$SUB_OUT")" -lt 2 ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "idle_state dim/lock sequence never appeared, got: $(cat "$SUB_OUT")"
		break
	fi
	sleep 0.1
done

case "$(cat "$SUB_OUT")" in
	*"idle_state dim"*"idle_state touch"*) ;;
	*) fail "expected 'idle_state dim' then 'idle_state touch ...', got: $(cat "$SUB_OUT")" ;;
esac

i=0
while [ ! -f "$LOCK_MARKER" ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "idle{} escalation action never ran (lock marker missing)"
		break
	fi
	sleep 0.1
done

kill "$SUB_PID" 2>/dev/null
SUB_PID=""

"$SHALEC_BIN" wm -q 2>/dev/null
wait "$SHALE_PID" 2>/dev/null
SHALE_PID=""

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "lua_config_stage4c_smoke: all checks passed"
exit 0
