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

expect_fail() {
	desc="$1"
	shift
	out=$("$@" 2>&1)
	status=$?
	if [ "$status" -eq 0 ]; then
		fail "$desc unexpectedly succeeded"
		return
	fi
	case "$out" in
		*"${EXPECT_FAIL_CONTAINS:-}"*) ;;
		*) fail "$desc expected error containing '${EXPECT_FAIL_CONTAINS:-}', got '$out'" ;;
	esac
}

export XDG_RUNTIME_DIR="$(mktemp -d)"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
SUB_OUT="$XDG_RUNTIME_DIR/subscribe.out"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"
CLIENT_LOG2="$XDG_RUNTIME_DIR/client2.log"

SHALE_PID=""
CLIENT_PID=""
CLIENT_PID2=""
SUB_PID=""

cleanup() {
	[ -n "$SUB_PID" ] && kill "$SUB_PID" 2>/dev/null
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$CLIENT_PID2" ] && kill "$CLIENT_PID2" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

# Extracts "x y width height" from a query -T rectangle field.
rect_of() {
	echo "$1" | sed -n 's/.*"rectangle":{"x":\(-\{0,1\}[0-9]*\),"y":\(-\{0,1\}[0-9]*\),"width":\([0-9]*\),"height":\([0-9]*\)}.*/\1 \2 \3 \4/p'
}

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

out=$("$SHALEC_BIN" query -D)
[ "$out" = "0" ] || fail "query -D expected default desktop '0', got '$out'"

"$SHALEC_BIN" desktop -f focused || fail "desktop -f focused failed"
"$SHALEC_BIN" desktop -a focused || fail "desktop -a focused failed"
"$SHALEC_BIN" desktop -n phase3 || fail "desktop -n phase3 failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "phase3" ] || fail "query -D after desktop rename expected 'phase3', got '$out'"
"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 failed"
"$SHALEC_BIN" desktop -a phase3 || fail "desktop -a phase3 failed"

out=$("$SHALEC_BIN" query -M)
[ "$out" = "0" ] || fail "query -M expected default monitor '0', got '$out'"

out=$("$SHALEC_BIN" query -H)
case "$out" in
	"[]"*) ;;
	*) fail "query -H expected JSON array, got '$out'" ;;
esac

out=$("$SHALEC_BIN" query -S)
case "$out" in
	"[]"*) ;;
	*) fail "query -S expected JSON array, got '$out'" ;;
esac

out=$("$SHALEC_BIN" query --effects)
[ "$out" = "[]" ] || fail "query --effects expected Phase 6 placeholder [], got '$out'"

"$SHALEC_BIN" desktop -R || fail "desktop -R on empty desktop failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*'"client":null'*) ;;
	*) fail "query -T after desktop -R expected an empty receptacle leaf, got '$out'" ;;
esac

out=$("$SHALEC_BIN" config border_width)
[ "$out" = "2" ] || fail "config border_width default expected '2', got '$out'"

"$SHALEC_BIN" config border_width 7 || fail "config border_width 7 failed"
out=$("$SHALEC_BIN" config border_width)
[ "$out" = "7" ] || fail "config border_width after set expected '7', got '$out'"

EXPECT_FAIL_CONTAINS="scoped config requires"
expect_fail "scoped config get" "$SHALEC_BIN" config -m focused border_width
expect_fail "scoped config set" "$SHALEC_BIN" config -m focused border_width 9

out=$("$SHALEC_BIN" wm -g)
case "$out" in
	M*) ;;
	*) fail "wm -g expected a report-shaped string, got '$out'" ;;
esac

EXPECT_FAIL_CONTAINS="load-state is not yet implemented"
expect_fail "wm --load-state" "$SHALEC_BIN" wm --load-state "$XDG_RUNTIME_DIR/state.json"

"$SHALEC_BIN" wm --bind "super+q" -- sh -c 'echo hi' || fail "wm --bind failed"
"$SHALEC_BIN" wm --bind "super+r:h" -- sh -c 'echo resize-left' || fail "wm --bind locked chain failed"
"$SHALEC_BIN" wm --bind "~super+space" -- sh -c 'echo replay' || fail "wm --bind replay failed"
"$SHALEC_BIN" wm --bind "@space" -- sh -c 'echo release' || fail "wm --bind release failed"
out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+q"*) ;;
	*) fail "wm --binds expected to contain 'super+q', got '$out'" ;;
esac
case "$out" in
	*"super+r:h"*"~super+space"*"@space"*) ;;
	*) fail "wm --binds missing chain/replay/release bindings, got '$out'" ;;
esac
"$SHALEC_BIN" wm --unbind "super+q" || fail "wm --unbind failed"
"$SHALEC_BIN" wm --unbind "super+r:h" || fail "wm --unbind locked chain failed"
"$SHALEC_BIN" wm --unbind "~super+space" || fail "wm --unbind replay failed"
"$SHALEC_BIN" wm --unbind "@space" || fail "wm --unbind release failed"
out=$("$SHALEC_BIN" wm --binds)
case "$out" in
	*"super+q"*) fail "wm --binds still shows 'super+q' after --unbind" ;;
	*) ;;
esac
"$SHALEC_BIN" wm --unbind "super+q" \
	&& fail "wm --unbind on a non-existent combo should fail"
EXPECT_FAIL_CONTAINS="unknown modifier"
expect_fail "wm --bind invalid combo" "$SHALEC_BIN" wm --bind "notamod+q" -- sh -c 'echo bad'

"$SHALEC_BIN" rule -a Firefox state=floating || fail "rule -a failed"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*Firefox*) ;;
	*) fail "rule -l expected to contain 'Firefox', got '$out'" ;;
esac
"$SHALEC_BIN" rule -r all || fail "rule -r all failed"
out=$("$SHALEC_BIN" rule -l)
[ -z "$out" ] || fail "rule -l after 'rule -r all' expected empty, got '$out'"

EXPECT_FAIL_CONTAINS="unknown event type"
expect_fail "subscribe unknown event" "$SHALEC_BIN" subscribe not_an_event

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

>"$SUB_OUT"
"$SHALEC_BIN" subscribe desktop_layout >"$SUB_OUT" 2>&1 &
SUB_PID=$!
sleep 0.3
"$SHALEC_BIN" desktop -l monocle || fail "desktop -l monocle for terse subscribe failed"
sleep 0.3
if ! grep -q 'desktop_layout' "$SUB_OUT"; then
	fail "subscribe terse never saw a desktop_layout event"
	cat "$SUB_OUT" >&2
fi
kill "$SUB_PID" 2>/dev/null
SUB_PID=""
"$SHALEC_BIN" desktop -l tiled || fail "desktop -l tiled (restore after terse) failed"

EXPECT_FAIL_CONTAINS="moving desktops between monitors requires"
expect_fail "desktop -m focused" "$SHALEC_BIN" desktop -m focused
EXPECT_FAIL_CONTAINS="desktop swap requires"
expect_fail "desktop -s focused" "$SHALEC_BIN" desktop -s focused
EXPECT_FAIL_CONTAINS="desktop removal requires"
expect_fail "desktop -r" "$SHALEC_BIN" desktop -r
EXPECT_FAIL_CONTAINS="void spaces require Phase 5"
expect_fail "desktop --add-void" "$SHALEC_BIN" desktop --add-void focused

EXPECT_FAIL_CONTAINS="adding desktops requires"
expect_fail "monitor -a" "$SHALEC_BIN" monitor -a web
EXPECT_FAIL_CONTAINS="reordering desktops requires"
expect_fail "monitor -o" "$SHALEC_BIN" monitor -o web
EXPECT_FAIL_CONTAINS="monitor swap requires"
expect_fail "monitor -s" "$SHALEC_BIN" monitor -s focused

"$SHALEC_BIN" monitor -f focused || fail "monitor -f focused failed"

"$SHALEC_BIN" monitor -d phase3-mon || fail "monitor -d phase3-mon failed"
out=$("$SHALEC_BIN" query -D)
[ "$out" = "phase3-mon" ] || fail "query -D after monitor -d expected 'phase3-mon', got '$out'"
"$SHALEC_BIN" monitor -d phase3 || fail "monitor -d phase3 (restore) failed"

"$SHALEC_BIN" monitor -n mon0 || fail "monitor -n mon0 failed"
out=$("$SHALEC_BIN" query -M)
[ "$out" = "mon0" ] || fail "query -M after monitor -n expected 'mon0', got '$out'"

"$SHALEC_BIN" monitor --scale 2 || fail "monitor --scale 2 failed"
"$SHALEC_BIN" monitor --pos 0,0 || fail "monitor --pos 0,0 failed"

"$SHALEC_BIN" config scratchpad.spawn_command "" || fail "disable scratchpad spawn failed"
"$SHALEC_BIN" config scratchpad.profile_music "" || fail "set empty scratchpad profile failed"
"$SHALEC_BIN" scratchpad toggle || fail "scratchpad toggle failed"
"$SHALEC_BIN" scratchpad toggle music || fail "scratchpad toggle profile failed"
"$SHALEC_BIN" scratchpad toggle last || fail "scratchpad toggle last failed"
"$SHALEC_BIN" scratchpad hide || fail "scratchpad hide failed"
"$SHALEC_BIN" scratchpad hide music || fail "scratchpad hide profile failed"
"$SHALEC_BIN" scratchpad hide_focused || fail "scratchpad hide_focused failed"
"$SHALEC_BIN" scratchpad close || fail "scratchpad close failed"
"$SHALEC_BIN" scratchpad close music || fail "scratchpad close profile failed"
"$SHALEC_BIN" scratchpad cycle || fail "scratchpad cycle failed"
"$SHALEC_BIN" scratchpad list-profiles || fail "scratchpad list-profiles failed"
EXPECT_FAIL_CONTAINS="scratchpad promote requires Phase 5"
expect_fail "scratchpad promote" "$SHALEC_BIN" scratchpad promote
expect_fail "scratchpad promote last" "$SHALEC_BIN" scratchpad promote last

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

	"$SHALEC_BIN" node -t fullscreen || fail "node -t fullscreen failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"state":"fullscreen"'*) ;;
		*) fail "query -T -n focused after 'node -t fullscreen' expected state=fullscreen, got '$out'" ;;
	esac

	"$SHALEC_BIN" node -t tiled || fail "node -t tiled (restore after fullscreen) failed"

	"$SHALEC_BIN" node -F horizontal || fail "node -F horizontal failed"
	"$SHALEC_BIN" node --insert-receptacle || fail "node --insert-receptacle failed"
	"$SHALEC_BIN" node -E || fail "node -E equalize failed"
	"$SHALEC_BIN" node -B || fail "node -B balance failed"
	"$SHALEC_BIN" node -C forward || fail "node -C forward failed"
	"$SHALEC_BIN" node -C backward || fail "node -C backward failed"

	EXPECT_FAIL_CONTAINS="node transfer to desktop requires"
	expect_fail "node -d focused" "$SHALEC_BIN" node -d focused
	EXPECT_FAIL_CONTAINS="node transfer to monitor requires"
	expect_fail "node -m focused" "$SHALEC_BIN" node -m focused

	"$SHALEC_BIN" node -g urgent=on || fail "node -g urgent=on failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"flags":['*'"urgent"'*) ;;
		*) fail "query -T -n focused after 'node -g urgent=on' expected urgent flag, got '$out'" ;;
	esac
	"$SHALEC_BIN" node -g urgent=off || fail "node -g urgent=off failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"urgent"'*) fail "query -T -n focused after 'node -g urgent=off' still shows urgent flag" ;;
		*) ;;
	esac
	"$SHALEC_BIN" node -g urgent=toggle || fail "node -g urgent=toggle (on) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"urgent"'*) ;;
		*) fail "query -T -n focused after 'node -g urgent=toggle' expected urgent flag, got '$out'" ;;
	esac
	"$SHALEC_BIN" node -g urgent=toggle || fail "node -g urgent=toggle (off) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"urgent"'*) fail "query -T -n focused after second 'node -g urgent=toggle' still shows urgent flag" ;;
		*) ;;
	esac

	for side in below normal above; do
		"$SHALEC_BIN" node -l "$side" || fail "node -l $side failed"
		out=$("$SHALEC_BIN" query -T -n focused)
		case "$out" in
			*"\"layer\":\"$side\""*) ;;
			*) fail "query -T -n focused after 'node -l $side' expected layer=$side, got '$out'" ;;
		esac
	done
	"$SHALEC_BIN" node -l normal || fail "node -l normal (restore) failed"

	>"$SUB_OUT"
	"$SHALEC_BIN" subscribe node_presel --json >"$SUB_OUT" 2>&1 &
	SUB_PID=$!
	sleep 0.3
	"$SHALEC_BIN" node -i east || fail "node -i east failed"
	sleep 0.3
	"$SHALEC_BIN" node -o 0.75 || fail "node -o 0.75 failed"
	sleep 0.3
	kill "$SUB_PID" 2>/dev/null
	SUB_PID=""
	if ! grep -q '"event":"node_presel"' "$SUB_OUT"; then
		fail "subscribe never saw a node_presel event for 'node -i east'"
		cat "$SUB_OUT" >&2
	fi
	if ! grep -q '"dir":"east"' "$SUB_OUT"; then
		fail "node_presel event missing dir=east"
	fi
	if ! grep -q '"ratio":0.7500' "$SUB_OUT"; then
		fail "node_presel event never showed ratio=0.7500 after 'node -o 0.75'"
	fi
	"$SHALEC_BIN" node -i ~east || fail "node -i ~east (cancel presel) failed"

	"$SHALEC_BIN" scratchpad list-profiles || fail "scratchpad list-profiles failed"

	"$SHALEC_BIN" node -t floating || fail "node -t floating (geometry) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	set -- $(rect_of "$out")
	x0=$1; y0=$2; w0=$3; h0=$4

	"$SHALEC_BIN" node -v 15 20 || fail "node -v 15 20 (move) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	set -- $(rect_of "$out")
	x1=$1; y1=$2; w1=$3; h1=$4
	[ "$x1" -eq "$((x0 + 15))" ] || fail "node -v move: expected x=$((x0 + 15)), got x=$x1"
	[ "$y1" -eq "$((y0 + 20))" ] || fail "node -v move: expected y=$((y0 + 20)), got y=$y1"

	"$SHALEC_BIN" node -z left 10 0 || fail "node -z left 10 0 (resize) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	set -- $(rect_of "$out")
	x2=$1; w2=$3
	[ "$x2" -eq "$((x1 + 10))" ] || fail "node -z left resize: expected x=$((x1 + 10)), got x=$x2"
	[ "$w2" -eq "$((w1 - 10))" ] || fail "node -z left resize: expected width=$((w1 - 10)), got width=$w2"

	"$SHALEC_BIN" node -z bottom 0 12 || fail "node -z bottom 0 12 (resize) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	set -- $(rect_of "$out")
	h3=$4
	[ "$h3" -eq "$((h1 + 12))" ] || fail "node -z bottom resize: expected height=$((h1 + 12)), got height=$h3"

	"$SHALEC_BIN" node -t tiled || fail "node -t tiled (restore after geometry) failed"

	if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
		"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
		CLIENT_PID2=$!

		i=0
		while ! grep -q mapped "$CLIENT_LOG2" 2>/dev/null; do
			i=$((i + 1))
			if [ "$i" -gt 50 ]; then
				fail "second headless_client never reported mapped"
				cat "$CLIENT_LOG2" >&2
				break
			fi
			sleep 0.1
		done

		"$SHALEC_BIN" node -r 0.3 || fail "node -r 0.3 failed"
		out=$("$SHALEC_BIN" query -T)
		case "$out" in
			*'"split_ratio":0.3000'*) ;;
			*) fail "node -r 0.3 expected parent split_ratio 0.3000 in query -T, got '$out'" ;;
		esac

		kill "$CLIENT_PID2" 2>/dev/null
		CLIENT_PID2=""
	fi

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
