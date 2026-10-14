# wm -R (--restart-hard) disconnects every client and execv's a fresh
# compositor process (.wiki/reference/ipc.md's note on -r/-R). This MUST be the very
# last thing the contract suite does: everything after it talks to a brand
# new process with reset state, sharing the same $SHALE_PID (execv keeps
# the pid) and the same socket path (the new process unlinks/rebinds it).
# Do not source this file anywhere but last in test/contract_test.sh.

"$SHALEC_BIN" wm -R || fail "wm -R (restart-hard) failed"

i=0
came_back=0
while [ "$i" -lt 100 ]; do
	if "$SHALEC_BIN" wm -g >/dev/null 2>&1; then
		came_back=1
		break
	fi
	i=$((i + 1))
	sleep 0.1
done
if [ "$came_back" -ne 1 ]; then
	fail "shale never came back up after wm -R"
	cat "$SHALE_LOG" >&2
fi

out=$("$SHALEC_BIN" query -D)
[ "$out" = "Desktop" ] || fail "wm -R expected desktop state to reset to default 'Desktop', got '$out'"
out=$("$SHALEC_BIN" query -M)
[ "$out" = "Monitor" ] || fail "wm -R expected monitor state to reset to default 'Monitor', got '$out'"
out=$("$SHALEC_BIN" query -N)
[ -z "$out" ] || fail "wm -R expected no mapped nodes to survive, got '$out'"
