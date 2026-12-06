# Transient/dialog auto-float: a window with an xdg_toplevel parent set
# (WM_TRANSIENT_FOR's xdg-shell equivalent -- a Nemo-style "replace file?"
# confirm dialog is the real-world case that surfaced this, found via
# manual real-desktop testing, since headless contract tests never map a
# transient child before now) must float automatically instead of being
# force-tiled into a BSP slot. Gated on HEADLESS_CLIENT_BIN like node.sh.

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	SHALE_HEADLESS_CHILD=1 "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
	CLIENT_PID3=$!

	wait_until "transient: headless_client's child toplevel never reported child-mapped" 5 grep -q child-mapped "$CLIENT_LOG3" ||
		cat "$CLIENT_LOG3" >&2

	# Client roundtrip/log output can precede compositor map/focus completion.
	# Wait for the actual child, retaining the focus and geometry assertions.
	wait_until "transient: child toplevel never became focused" 5 focused_has '"title":"shale-contract-test-child"'
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"title":"shale-contract-test-child"'*'"state":"floating"'*) ;;
		*'"state":"floating"'*'"title":"shale-contract-test-child"'*) ;;
		*) fail "transient: expected the auto-floated child toplevel focused with state=floating, got '$out'" ;;
	esac
	case "$out" in
		*'"width":84,"height":64'*'"title":"shale-contract-test-child"'*) ;;
		*) fail "transient: expected natural 80x60 child plus 2px border centered as 84x64, got '$out'" ;;
	esac

	kill "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID3=""
	"$SHALEC_BIN" query -M >/dev/null || fail "transient: server unresponsive after transient auto-float check"
fi
