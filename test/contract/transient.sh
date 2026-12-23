# Transient/dialog auto-float: a window with an xdg_toplevel parent set
# (WM_TRANSIENT_FOR's xdg-shell equivalent -- a Nemo-style "replace file?"
# confirm dialog is the real-world case that surfaced this, found via
# manual real-desktop testing, since headless contract tests never map a
# transient child before now) must float automatically instead of being
# force-tiled into a BSP slot. Gated on HEADLESS_CLIENT_BIN like node.sh.

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	# GTK gives a parent of another process just after the first frame ("late"), or after the window
	# has the size of its tile ("answered"). One that filled its tile chooses its size again ("fits").
	for child in 1 late answered fits; do
		SHALE_HEADLESS_CHILD=$child "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
		CLIENT_PID3=$!

		wait_until "transient, $child: headless_client's child toplevel never reported child-mapped" 5 grep -q child-mapped "$CLIENT_LOG3" ||
			cat "$CLIENT_LOG3" >&2

		# Client roundtrip/log output can precede compositor map/focus completion.
		# Wait for the actual child, retaining the focus and geometry assertions.
		wait_until "transient, $child: child toplevel never became focused" 5 focused_has '"title":"shale-contract-test-child"'
		out=$("$SHALEC_BIN" query -T -n focused)
		case "$out" in
			*'"title":"shale-contract-test-child"'*'"state":"floating"'*) ;;
			*'"state":"floating"'*'"title":"shale-contract-test-child"'*) ;;
			*) fail "transient, $child: expected the auto-floated child toplevel focused with state=floating, got '$out'" ;;
		esac
		case "$out" in
			*'"width":84,"height":64'*'"title":"shale-contract-test-child"'*) ;;
			*) fail "transient, $child: expected natural 80x60 child plus 2px border centered as 84x64, got '$out'" ;;
		esac

		kill "$CLIENT_PID3" 2>/dev/null
		wait "$CLIENT_PID3" 2>/dev/null
	done
	# A window that the user can have seen and used stays in its tile when it gets a parent.
	mkfifo "$XDG_RUNTIME_DIR/child-go"
	for used in key command; do
		SHALE_HEADLESS_CHILD=wait "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 <>"$XDG_RUNTIME_DIR/child-go" &
		CLIENT_PID3=$!
		wait_until "transient, $used: the child never got its tile" 5 grep -q child-answered "$CLIENT_LOG3"
		wait_until "transient, $used: child toplevel never became focused" 5 focused_has '"title":"shale-contract-test-child"'
		case $used in
			key) printf 'key 30 1\nkey 30 0\nquit\n' | "$INPUT_DRIVER_BIN" >/dev/null || fail "transient: input driver failed" ;;
			command) "$SHALEC_BIN" node -r 0.3 || fail "transient: node -r failed" ;;
		esac
		echo >"$XDG_RUNTIME_DIR/child-go"
		wait_until "transient, $used: the child never got its parent" 5 grep -q child-mapped "$CLIENT_LOG3"
		focused_has '"state":"tiled"' ||
			fail "transient, $used: expected the child in its tile, got '$("$SHALEC_BIN" query -T -n focused)'"
		kill "$CLIENT_PID3" 2>/dev/null
		wait "$CLIENT_PID3" 2>/dev/null
	done
	# A dialog that grows itself over the size of the monitor keeps its buttons in reach.
	SHALE_HEADLESS_CHILD=1 SHALE_HEADLESS_CHILD_RESIZE=1500x900 "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
	CLIENT_PID3=$!
	wait_until "transient: the child toplevel never grew" 5 grep -q child-resized "$CLIENT_LOG3"
	focused_has '"x":0,"y":0,"width":1280,"height":720},"state":"floating"' ||
		fail "transient: expected a child of 1500x900 in the 1280x720 of the desktop, got '$("$SHALEC_BIN" query -T -n focused)'"

	kill "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID3=""
	"$SHALEC_BIN" query -M >/dev/null || fail "transient: server unresponsive after transient auto-float check"
fi
