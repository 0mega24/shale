# waybar-module smoke: exercises the same IPC surface a waybar-style status
# module would actually use -- an identity-bearing monitor query at
# startup, a live --json event subscription for incremental redraws, and
# terse one-shot queries for workspace/window text -- and checks the JSON
# shapes stay stable together, not just in isolation (docs/ipc.md §6/§9).
# Gated on HEADLESS_CLIENT_BIN like contract/node.sh, since a window needs
# to map before there's a real node to focus/query.
#
# Subscribes to node_add/node_remove alongside node_focus/desktop_focus:
# these two were found unemitted anywhere in the codebase while first
# writing this test (see the "Event catalogue gap" note in the project history)
# and are now wired from the actual tree insert/remove sites in
# src/tree.c, so a bar module can redraw its window list on window
# map/unmap without polling. node_stack/node_geometry/pointer_action/
# report remain unemitted -- that part of the gap is still open.

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	# A waybar output/monitor module reads this once at startup to label
	# each output.
	out=$("$SHALEC_BIN" query -M --json)
	case "$out" in
		*'"connector"'*'"identity"'*'"rectangle"'*) ;;
		*) fail "waybar: query -M --json missing expected identity fields, got '$out'" ;;
	esac

	# A workspace/window-title module subscribes once and redraws on
	# every event rather than polling.
	WAYBAR_SUB_OUT="$XDG_RUNTIME_DIR/waybar_sub.out"
	"$SHALEC_BIN" subscribe --json node_add node_remove node_focus desktop_focus \
		>"$WAYBAR_SUB_OUT" 2>&1 &
	SUB_PID=$!
	subscribe_ready "$SUB_PID"

	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
	CLIENT_PID3=$!
	wait_for_mapped_client "$CLIENT_LOG3"
	wait_until "waybar: node_add never arrived" 5 grep -q '"event":"node_add"' "$WAYBAR_SUB_OUT"

	if ! grep -q '"event":"node_add"' "$WAYBAR_SUB_OUT"; then
		fail "waybar: subscribe --json never saw node_add for a newly mapped window"
		cat "$WAYBAR_SUB_OUT" >&2
	fi

	"$SHALEC_BIN" node -f newest.window >/dev/null 2>&1 || fail "waybar: node -f newest.window failed"
	wait_until "waybar: node_focus never arrived" 5 grep -q '"event":"node_focus"' "$WAYBAR_SUB_OUT"

	if ! grep -q '"event":"node_focus"' "$WAYBAR_SUB_OUT"; then
		fail "waybar: subscribe --json never saw node_focus after 'node -f newest.window'"
		cat "$WAYBAR_SUB_OUT" >&2
	fi

	closing_pid="$CLIENT_PID3"
	kill "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID3=""
	wait_until "waybar: closed client never exited" 5 pid_gone "$closing_pid"
	wait_until "waybar: node_remove never arrived" 5 grep -q '"event":"node_remove"' "$WAYBAR_SUB_OUT"

	if ! grep -q '"event":"node_remove"' "$WAYBAR_SUB_OUT"; then
		fail "waybar: subscribe --json never saw node_remove for a closed window"
		cat "$WAYBAR_SUB_OUT" >&2
	fi

	kill "$SUB_PID" 2>/dev/null
	SUB_PID=""

	# A workspace-occupancy module polls these terse forms for the
	# current desktop/monitor name and the set of occupied nodes.
	out=$("$SHALEC_BIN" query -D)
	[ -n "$out" ] || fail "waybar: query -D returned empty output"

	"$SHALEC_BIN" query -M >/dev/null || fail "waybar: server unresponsive after waybar-module smoke"
fi
