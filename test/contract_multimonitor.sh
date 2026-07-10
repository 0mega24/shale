#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"

SHALE_PID=""
CLIENT_PID=""

cleanup() {
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

SHALE_HEADLESS_EXTRA_OUTPUTS=1 WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 \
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

out=$("$SHALEC_BIN" query -M)
mon_count=$(printf '%s\n' "$out" | grep -c .)
[ "$mon_count" -eq 2 ] || fail "expected 2 headless monitors, got $mon_count: $out"

"$SHALEC_BIN" monitor -f next || fail "monitor -f next failed"
out=$("$SHALEC_BIN" query -T)
[ "$out" = "null" ] || fail "query -T on second empty monitor expected null, got '$out'"

"$SHALEC_BIN" monitor -f prev || fail "monitor -f prev failed"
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

out=$("$SHALEC_BIN" query -T)
nid=$(window_ids_of "$out" | sed -n '1p')
case "$nid" in
	0x*) ;;
	*) fail "could not extract mapped node id before node -m, got '$out'" ;;
esac
nidfield="\"id\":\"$nid\""

"$SHALEC_BIN" node -m next || fail "node -m next failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*"$nidfield"*) fail "query -T on source monitor after node -m next should not contain $nid, got '$out'" ;;
	*) ;;
esac

"$SHALEC_BIN" monitor -f next || fail "monitor -f next after node -m failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*"$nidfield"*) ;;
	*) fail "query -T on destination monitor expected $nid after node -m next, got '$out'" ;;
esac

"$SHALEC_BIN" node -m prev || fail "node -m prev failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*"$nidfield"*) fail "query -T on second monitor after node -m prev should not contain $nid, got '$out'" ;;
	*) ;;
esac

"$SHALEC_BIN" monitor -f prev || fail "monitor -f prev after moving node back failed"
out=$("$SHALEC_BIN" query -T)
case "$out" in
	*"$nidfield"*) ;;
	*) fail "query -T on original monitor expected $nid after node -m prev, got '$out'" ;;
esac

"$SHALEC_BIN" wm -q || fail "wm -q failed"

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "contract_multimonitor: all checks passed"
exit 0
