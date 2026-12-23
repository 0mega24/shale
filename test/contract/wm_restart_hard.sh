# wm -R (--restart-hard) disconnects every client and execv's a fresh
# compositor process (docs/ipc.md's note on -r/-R). This MUST be the last
# fragment of its family: everything after it talks to a brand new process
# with reset state, sharing the same $SHALE_PID (execv keeps the pid) and the
# same socket path (the new process unlinks/rebinds it).
# The fragment changes desktop, monitor and node state first, so the checks
# after wm -R prove the restart threw that state away in any family.

workspaces 'workspace("before-restart", {"any"})'
"$SHALEC_BIN" monitor -n before-restart || fail "monitor -n before wm -R failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	[ -n "$("$SHALEC_BIN" query -N)" ] || fail "wm -R setup expected a mapped node"
fi
[ "$("$SHALEC_BIN" query -D)" = "before-restart" ] || fail "wm -R setup expected desktop 'before-restart'"
[ "$("$SHALEC_BIN" query -M)" = "before-restart" ] || fail "wm -R setup expected monitor 'before-restart'"

rm "$XDG_CONFIG_HOME/shale/init.lua"
"$SHALEC_BIN" wm -R || fail "wm -R (restart-hard) failed"

wait_until "shale never came back up after wm -R" 10 "$SHALEC_BIN" wm -g || cat "$SHALE_LOG" >&2

out=$("$SHALEC_BIN" query -D | tr '\n' ' ')
[ "$out" = "1 2 3 4 5 6 7 8 9 0 " ] || fail "wm -R expected the workspaces of no config, got '$out'"
out=$("$SHALEC_BIN" query -M)
[ "$out" = "HEADLESS-1" ] || fail "wm -R expected the monitor to have the name of its connector, got '$out'"
out=$("$SHALEC_BIN" query -N)
[ -z "$out" ] || fail "wm -R expected no mapped nodes to survive, got '$out'"
