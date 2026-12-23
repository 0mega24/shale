#!/bin/sh
# shale-9yg: the client that starts Xwayland gets its window, and a window that stops being
# override-redirect enters the tree. A flush or a reply that wlroots reads
# can move X events to the queue of xcb, and wlroots reads that queue only when more X traffic
# comes. queue_x11_events.c makes this happen every time.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

shale_env
end="$XDG_RUNTIME_DIR/end"

cleanup() {
	touch "$end"
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

shale_start LD_PRELOAD="$QUEUE_X11_EVENTS_SO" "$SHALE_BIN"
display=$(sed -n 's/.*xwayland: DISPLAY=\(:[0-9]*\).*/\1/p' "$SHALE_LOG" | head -n1)

# check_window <case> <x11_client steps>
check_window() {
	_case=$1
	shift
	rm -f "$end"
	DISPLAY="$display" timeout -k 2 40 "$X11_CLIENT_BIN" "$@" wait-file "$end" >/dev/null 2>&1 &
	client=$!
	wait_until "$_case: the X11 window is lost" 10 tree_has '"app_id":"XStep"'
	touch "$end"
	wait "$client"
}

check_window "first start" map
wait_until "the first window stayed" 5 tree_lacks '"app_id":"XStep"'
check_window "override-redirect change" override-redirect on map sleep 500 override-redirect off move 300 300
wait_until "idle Xwayland never exited" 20 grep -q "Restarting Xwayland (lazy)" "$SHALE_LOG"
check_window "start after an idle exit" map

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

finish contract_xwayland_wake
