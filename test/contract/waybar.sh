# waybar-module smoke: exercises the same IPC surface a waybar-style status
# module would actually use -- an identity-bearing monitor query at
# startup, a live --json event subscription for incremental redraws, and
# terse one-shot queries for workspace/window text -- and checks the JSON
# shapes stay stable together, not just in isolation (docs/ipc.md §6/§9).
# Gated on HEADLESS_CLIENT_BIN like contract/node.sh, since a window needs
# to map before there's a real node to focus/query.
#
# Deliberately does NOT subscribe to node_add/node_remove/node_stack/
# node_geometry/pointer_action/report: a source audit found these event
# types are accepted by `subscribe` and documented in docs/ipc.md's event
# catalogue, but nothing in the codebase ever emits them (only
# monitor_focus, desktop_focus, desktop_layout, node_focus, node_activate,
# node_swap, node_transfer, node_flag, node_presel, and node_state are
# actually wired to an emit site) -- see the "Event catalogue gap" note in
# PROJECT_STATUS.md. A bar module that redraws its workspace/window list on
# window map/unmap can't be built against this yet; this smoke test only
# exercises the events table-driven module and node_focus/desktop_focus.

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	# A waybar output/monitor module reads this once at startup to label
	# each output.
	out=$("$SHALEC_BIN" query -M --json)
	case "$out" in
		*'"connector"'*'"identity"'*'"rectangle"'*) ;;
		*) fail "waybar: query -M --json missing expected identity fields, got '$out'" ;;
	esac

	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
	CLIENT_PID3=$!
	wait_for_mapped_client "$CLIENT_LOG3"

	# A workspace/window-title module subscribes once and redraws on
	# every event rather than polling.
	WAYBAR_SUB_OUT="$XDG_RUNTIME_DIR/waybar_sub.out"
	"$SHALEC_BIN" subscribe --json node_focus desktop_focus >"$WAYBAR_SUB_OUT" 2>&1 &
	SUB_PID=$!
	sleep 0.3

	"$SHALEC_BIN" node -f newest.window >/dev/null 2>&1 || fail "waybar: node -f newest.window failed"
	sleep 0.3

	if ! grep -q '"event":"node_focus"' "$WAYBAR_SUB_OUT"; then
		fail "waybar: subscribe --json never saw node_focus after 'node -f newest.window'"
		cat "$WAYBAR_SUB_OUT" >&2
	fi

	kill "$SUB_PID" 2>/dev/null
	SUB_PID=""

	# A workspace-occupancy module polls these terse forms for the
	# current desktop/monitor name and the set of occupied nodes.
	out=$("$SHALEC_BIN" query -D)
	[ -n "$out" ] || fail "waybar: query -D returned empty output"
	out=$("$SHALEC_BIN" query -N)
	case "$out" in
		0x*) ;;
		*) fail "waybar: query -N with a mapped window expected a hex node id, got '$out'" ;;
	esac

	kill "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID3=""

	"$SHALEC_BIN" query -M >/dev/null || fail "waybar: server unresponsive after waybar-module smoke"
fi
