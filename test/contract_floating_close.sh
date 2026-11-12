#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
CLIENT_LOG1="$XDG_RUNTIME_DIR/client1.log"
CLIENT_LOG2="$XDG_RUNTIME_DIR/client2.log"
CLIENT_LOG3="$XDG_RUNTIME_DIR/client3.log"

SHALE_PID=""
CLIENT_PID1=""
CLIENT_PID2=""
CLIENT_PID3=""

cleanup() {
	[ -n "$CLIENT_PID1" ] && kill "$CLIENT_PID1" 2>/dev/null
	[ -n "$CLIENT_PID2" ] && kill "$CLIENT_PID2" 2>/dev/null
	[ -n "$CLIENT_PID3" ] && kill "$CLIENT_PID3" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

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

wait_for_log() {
	log=$1
	i=0
	while ! grep -q mapped "$log" 2>/dev/null; do
		i=$((i + 1))
		if [ "$i" -gt 100 ]; then
			fail "$log never reported mapped"
			cat "$log" >&2
			cat "$SHALE_LOG" >&2
			return
		fi
		sleep 0.1
	done
}

count_nodes() {
	out=$("$SHALEC_BIN" query -T)
	window_ids_of "$out" | grep -c '^0x'
}

SHALE_HEADLESS_APP_ID=FloatCloseA SHALE_HEADLESS_TITLE=FloatCloseA \
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG1" 2>&1 &
CLIENT_PID1=$!
wait_for_log "$CLIENT_LOG1"

SHALE_HEADLESS_APP_ID=FloatCloseB SHALE_HEADLESS_TITLE=FloatCloseB \
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
CLIENT_PID2=$!
wait_for_log "$CLIENT_LOG2"

SHALE_HEADLESS_APP_ID=FloatCloseC SHALE_HEADLESS_TITLE=FloatCloseC \
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
CLIENT_PID3=$!
wait_for_log "$CLIENT_LOG3"

i=0
while [ "$(count_nodes)" -ne 3 ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "expected three mapped nodes, got '$("$SHALEC_BIN" query -T)'"
		break
	fi
	sleep 0.1
done

ids=$(window_ids_of "$("$SHALEC_BIN" query -T)")
id_a=$(printf '%s\n' "$ids" | sed -n '1p')
id_b=$(printf '%s\n' "$ids" | sed -n '2p')
id_c=$(printf '%s\n' "$ids" | sed -n '3p')
[ -n "$id_a" ] || fail "could not find first mapped node in query -T"
[ -n "$id_b" ] || fail "could not find second mapped node in query -T"
[ -n "$id_c" ] || fail "could not find third mapped node in query -T"
"$SHALEC_BIN" node "$id_b" -t floating \
	|| fail "node -t floating on middle client failed"

# Fullscreen the last client too: shale_tree_set_fullscreen() now detaches a
# tiled window from the BSP tree and gives it a synthetic floating.entries
# membership (see src/tree.c). Closing it while still fullscreen exercises
# the shale_tree_remove_floating_toplevel() cleanup path instead of
# shale_tree_remove_toplevel(), which would try (and fail/corrupt state) to
# unlink an already-detached node from the tree.
"$SHALEC_BIN" node "$id_c" -t fullscreen \
	|| fail "node -t fullscreen on last client failed"

# Closing a focused floating window must hand keyboard focus to a remaining
# window instead of leaving the seat unfocused.
"$SHALEC_BIN" node "$id_b" -f || fail "node -f on floating client failed"
"$SHALEC_BIN" node "$id_b" -c || fail "node -c on focused floating client failed"
i=0
while "$SHALEC_BIN" query -T -n "$id_b" >/dev/null 2>&1; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "$id_b remained after node -c"
		break
	fi
	sleep 0.1
done
case "$("$SHALEC_BIN" query --windows)" in
	*'"focused":true'*) ;;
	*) fail "closing the focused floating window left no window keyboard-focused" ;;
esac

for id in "$id_a" "$id_c"; do
	"$SHALEC_BIN" node "$id" -c || fail "node -c $id failed"
	i=0
	while "$SHALEC_BIN" query -T -n "$id" >/dev/null 2>&1; do
		i=$((i + 1))
		if [ "$i" -gt 50 ]; then
			fail "$id remained after node -c: '$("$SHALEC_BIN" query -T)'"
			break
		fi
		sleep 0.1
	done
done

out=$("$SHALEC_BIN" query -N)
[ -z "$out" ] || fail "all clients closed but query -N returned '$out'"
kill -0 "$SHALE_PID" 2>/dev/null || fail "shale exited during mixed tiled/floating/fullscreen close"

shale_stop_and_check "$SHALE_PID" "$SHALE_LOG"
SHALE_PID=""

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "contract_floating_close: all checks passed"
exit 0
