#!/bin/sh
# Regression test for a real bug found 2026-07-29 while dogfooding a real
# init.lua: shale_scratchpad_toggle(PROFILE) for a NAMED profile (not the
# bare `scratchpad toggle`) never found its own already-mapped window
# (shale_scratchpad_add() tagged entries by the client's app_id, while
# toggle() looks them up by PROFILE NAME -- these only matched by accident
# when a profile's spawn command's --class happened to equal the profile
# name). Every toggle press therefore just spawned another client instead
# of hiding/showing the existing one -- visible as a new terminal
# "flickering" open on every press of a held or repeated bind.
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
export XDG_CONFIG_HOME="$XDG_RUNTIME_DIR/no-user-config"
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

# Deliberately name the profile something OTHER than the client's app_id,
# same shape as a real config (e.g. `--class shale-scratch-term` for a
# profile named "term") -- this is exactly the case that never worked.
# Scratchpad windows never enter the BSP tree at all (docs/ipc.md §10), so
# `query -N` can't see them either way -- spawned headless_client instances
# inherit shale's own stdout/stderr (the fork/setsid/exec spawn path never
# redirects a child's fds), which lands their "mapped" print in SHALE_LOG,
# so that's what this counts instead.
"$SHALEC_BIN" config scratchpad.profile_term \
	"env SHALE_HEADLESS_APP_ID=probe-term setsid $HEADLESS_CLIENT_BIN" ||
	fail "config scratchpad.profile_term failed"
"$SHALEC_BIN" rule -a probe-term state=scratch || fail "rule -a probe-term failed"

mapped_count() {
	grep -c '^mapped$' "$SHALE_LOG" 2>/dev/null || true
}

# Fire the toggle bind twice back-to-back, simulating a slow-starting
# client plus a repeated/held bind -- before the fix, this forked a second
# client instead of the first one ever getting a chance to map.
"$SHALEC_BIN" scratchpad toggle term || fail "first scratchpad toggle term failed"
"$SHALEC_BIN" scratchpad toggle term || fail "second scratchpad toggle term failed"

i=0
while [ "$(mapped_count)" -lt 1 ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "probe-term client never mapped"
		break
	fi
	sleep 0.1
done
# give any wrongly-double-spawned second client time to map too, if the
# race guard is broken
sleep 0.3

count=$(mapped_count)
[ "$count" -eq 1 ] || fail "expected exactly 1 scratchpad client after two rapid toggles, got $count"

# Once mapped, find_for_profile("term") must find it by the PROFILE name,
# not by app_id ("probe-term" != "term") -- toggling again must HIDE the
# now-visible, focused window rather than spawning yet another one.
"$SHALEC_BIN" scratchpad toggle term || fail "third scratchpad toggle term (hide) failed"
sleep 0.3
count=$(mapped_count)
[ "$count" -eq 1 ] || fail "hide toggle spawned a duplicate instead of hiding, mapped count=$count"

"$SHALEC_BIN" wm -q 2>/dev/null
wait "$SHALE_PID" 2>/dev/null
SHALE_PID=""

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "scratchpad_toggle_race_smoke: all checks passed"
exit 0
