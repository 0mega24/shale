#!/bin/sh
# Layer 2 contract test (docs/testing.md): drives a real headless `shale`
# over the real IPC socket with the real `shalec` client, proving the
# transport/parser/exec/event-bus pipeline works end to end. Not every
# subject/verb pair is scripted here -- see docs/roadmap.md Phase 3 scope
# notes for what's covered.
set -u

FAILURES=0
fail() {
	echo "FAIL: $1" >&2
	FAILURES=$((FAILURES + 1))
}

export XDG_RUNTIME_DIR="$(mktemp -d)"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
SUB_OUT="$XDG_RUNTIME_DIR/subscribe.out"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"

SHALE_PID=""
CLIENT_PID=""
SUB_PID=""

cleanup() {
	[ -n "$SUB_PID" ] && kill "$SUB_PID" 2>/dev/null
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 \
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

out=$("$SHALEC_BIN" query -T)
[ "$out" = "null" ] || fail "query -T with no windows expected 'null', got '$out'"

out=$("$SHALEC_BIN" config border_width)
[ "$out" = "2" ] || fail "config border_width default expected '2', got '$out'"

"$SHALEC_BIN" config border_width 7 || fail "config border_width 7 failed"
out=$("$SHALEC_BIN" config border_width)
[ "$out" = "7" ] || fail "config border_width after set expected '7', got '$out'"

out=$("$SHALEC_BIN" wm -g)
case "$out" in
	M*) ;;
	*) fail "wm -g expected a report-shaped string, got '$out'" ;;
esac

"$SHALEC_BIN" wm --bind "super+q" -- sh -c 'echo hi' || fail "wm --bind failed"
out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+q"*) ;;
	*) fail "wm --binds expected to contain 'super+q', got '$out'" ;;
esac
"$SHALEC_BIN" wm --unbind "super+q" || fail "wm --unbind failed"
out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+q"*) fail "wm --binds still shows 'super+q' after --unbind" ;;
	*) ;;
esac
"$SHALEC_BIN" wm --unbind "super+q" \
	&& fail "wm --unbind on a non-existent combo should fail"

"$SHALEC_BIN" rule -a Firefox state=floating || fail "rule -a failed"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*Firefox*) ;;
	*) fail "rule -l expected to contain 'Firefox', got '$out'" ;;
esac
"$SHALEC_BIN" rule -r all || fail "rule -r all failed"
out=$("$SHALEC_BIN" rule -l)
[ -z "$out" ] || fail "rule -l after 'rule -r all' expected empty, got '$out'"

"$SHALEC_BIN" subscribe desktop_layout --json >"$SUB_OUT" 2>&1 &
SUB_PID=$!
sleep 0.3
"$SHALEC_BIN" desktop -l monocle || fail "desktop -l monocle failed"
sleep 0.3
if ! grep -q '"event":"desktop_layout"' "$SUB_OUT"; then
	fail "subscribe --json never saw a desktop_layout event"
	cat "$SUB_OUT" >&2
fi
if ! grep -q '"layout":"monocle"' "$SUB_OUT"; then
	fail "subscribe --json desktop_layout event missing layout=monocle"
fi
kill "$SUB_PID" 2>/dev/null
SUB_PID=""
"$SHALEC_BIN" desktop -l tiled || fail "desktop -l tiled (restore) failed"

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!

	i=0
	while ! grep -q mapped "$CLIENT_LOG" 2>/dev/null; do
		i=$((i + 1))
		if [ "$i" -gt 50 ]; then
			fail "headless_client never reported mapped"
			cat "$CLIENT_LOG" >&2
			break
		fi
		sleep 0.1
	done

	out=$("$SHALEC_BIN" query -N)
	case "$out" in
		0x*) ;;
		*) fail "query -N with a mapped window expected a hex node id, got '$out'" ;;
	esac

	"$SHALEC_BIN" node -t floating || fail "node -t floating failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"state":"floating"'*) ;;
		*) fail "query -T -n focused after 'node -t floating' expected state=floating, got '$out'" ;;
	esac

	"$SHALEC_BIN" node -t tiled || fail "node -t tiled (restore) failed"
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*'"state":"tiled"'*) ;;
		*) fail "query -T after 'node -t tiled' expected state=tiled, got '$out'" ;;
	esac

	"$SHALEC_BIN" node -F horizontal || fail "node -F horizontal failed"
	"$SHALEC_BIN" scratchpad list-profiles || fail "scratchpad list-profiles failed"

	kill "$CLIENT_PID" 2>/dev/null
	CLIENT_PID=""
else
	echo "skipping mapped-window checks: no headless_client binary" >&2
fi

"$SHALEC_BIN" wm -q || fail "wm -q failed"

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "contract_test: all checks passed"
exit 0
