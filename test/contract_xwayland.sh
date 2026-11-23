#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
X11_LOG="$XDG_RUNTIME_DIR/x11.log"

SHALE_PID=""

cleanup() {
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

startup="$X11_CLIENT_BIN >'$X11_LOG' 2>&1"
if [ "${SHALE_XWAYLAND_USE_STARTUP:-0}" = 1 ]; then
	shale_start "$SHALE_BIN" -s "$startup"
else
	# Exercise plain startup, with X11 launch from Lua autostart instead of -s.
	mkdir -p "$XDG_CONFIG_HOME/shale"
	echo 'autostart(os.getenv("SHALE_X11_PROBE_COMMAND"))' >"$XDG_CONFIG_HOME/shale/init.lua"
	shale_start SHALE_X11_PROBE_COMMAND="$startup" "$SHALE_BIN"
fi

i=0
while ! grep -q mapped "$X11_LOG" 2>/dev/null; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		fail "x11_client never reported mapped"
		cat "$X11_LOG" >&2
		cat "$SHALE_LOG" >&2
		break
	fi
	sleep 0.1
done

# XCB's mapped log precedes compositor association/map processing.
i=0
while :; do
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*'"app_id":"XProbe"'*'"title":"xwayland-contract"'*) break ;;
	esac
	i=$((i + 1))
	[ "$i" -gt 100 ] && break
	sleep 0.05
done
case "$out" in
	*'"app_id":"XProbe"'*'"title":"xwayland-contract"'*) ;;
	*) fail "query -T expected managed Xwayland XProbe client, got '$out'"
	   cat "$SHALE_LOG" >&2 ;;
esac

out=$(WAYLAND_DISPLAY=wayland-0 timeout 20 "$EXT_IMAGE_COPY_CLIENT_BIN" XProbe --any-size 2>&1)
status=$?
[ "$status" -eq 0 ] || fail "X11 isolated image capture failed $status: $out"
case "$out" in
 *"captured-window "*) ;;
 *) fail "X11 capture did not produce a window frame: $out" ;;
esac

"$SHALEC_BIN" rule -a XProbe state=floating || fail "rule -a XProbe state=floating failed"
"$SHALEC_BIN" node -k || fail "node -k on Xwayland client failed"

i=0
while [ "$("$SHALEC_BIN" query -N 2>/dev/null)" != "" ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		out=$("$SHALEC_BIN" query -T)
		fail "Xwayland node remained after node -k: '$out'"
		break
	fi
	sleep 0.1
done

# The step list: one window maps, then is destroyed, with no scenario-specific client.
display=$(sed -n 's/.*xwayland: DISPLAY=\(:[0-9]*\).*/\1/p' "$SHALE_LOG" | head -n1)
[ -n "$display" ] || fail "x11 steps: no xwayland DISPLAY in $SHALE_LOG"
go="$XDG_RUNTIME_DIR/xstep-go"
DISPLAY="$display" timeout 10 "$X11_CLIENT_BIN" map wait-file "$go" destroy >"$XDG_RUNTIME_DIR/xstep.log" 2>&1 &
steps_pid=$!
i=0
until "$SHALEC_BIN" query -T | grep -q '"app_id":"XStep"'; do
	i=$((i + 1))
	[ "$i" -gt 100 ] && { fail "x11 steps: XStep never mapped: $(cat "$XDG_RUNTIME_DIR/xstep.log")"; break; }
	sleep 0.05
done
touch "$go"
wait "$steps_pid" || fail "x11 steps exited with an error: $(cat "$XDG_RUNTIME_DIR/xstep.log")"
i=0
while "$SHALEC_BIN" query -T | grep -q '"app_id":"XStep"'; do
	i=$((i + 1))
	[ "$i" -gt 100 ] && { fail "x11 steps: XStep stayed after destroy"; break; }
	sleep 0.05
done
for bad in "nosuchstep" "override-redirect maybe" "move 1 x"; do
	# shellcheck disable=SC2086 # each case is a word list
	if DISPLAY="$display" timeout 10 "$X11_CLIENT_BIN" $bad >/dev/null 2>&1; then
		fail "x11 steps: '$bad' should fail"
	fi
done

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "contract_xwayland: all checks passed"
exit 0
