#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# shale-session must log to $XDG_STATE_HOME/shale/shale.log by default, let a caller's -l win,
# leave the core dump limit alone, and say when there is no terminal for the first config. Runs the launcher with a stub shale that records its argv.
set -eu

fail() { echo "FAIL: $*" >&2; exit 1; }

: "${SHALE_SESSION_LAUNCHER:?set to contrib/shale-session}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
bin="$tmp/bin"
mkdir "$bin"

cp "$SHALE_SESSION_LAUNCHER" "$bin/shale-session"
chmod 755 "$bin/shale-session"
cat > "$bin/shale" <<'EOF'
#!/bin/sh
printf '%s\n' "$@" > "$SHALE_TEST_ARGS"
ulimit -c > "$SHALE_TEST_ULIMIT"
EOF
chmod 755 "$bin/shale"

# Keep dbus-run-session out of the test. A raised soft limit makes a change visible.
# shellcheck disable=SC3045 # dash and bash have both
ulimit -S -c 4096 2>/dev/null || true
# shellcheck disable=SC3045
want_ulimit=$(ulimit -c)
export DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent
export XDG_STATE_HOME="$tmp/state"
export SHALE_TEST_ARGS="$tmp/args" SHALE_TEST_ULIMIT="$tmp/ulimit"
unset SHALE_LOG_FILE

# Default: no caller -l, so the launcher adds its own.
sh "$bin/shale-session" -s start
[ -d "$tmp/state/shale" ] || fail "state folder not created"
want="-l
$tmp/state/shale/shale.log
-s
start"
[ "$(cat "$SHALE_TEST_ARGS")" = "$want" ] || fail "default -l: got $(tr '\n' ' ' < "$SHALE_TEST_ARGS")"
[ "$(cat "$SHALE_TEST_ULIMIT")" = "$want_ulimit" ] || fail "core dump limit changed"

# A caller's -l comes later, and getopt keeps the last -l.
sh "$bin/shale-session" -l "$tmp/mine.log"
want="-l
$tmp/state/shale/shale.log
-l
$tmp/mine.log"
[ "$(cat "$SHALE_TEST_ARGS")" = "$want" ] || fail "caller -l does not win"

# SHALE_LOG_FILE set: the launcher adds no -l.
SHALE_LOG_FILE="$tmp/env.log" sh "$bin/shale-session" -s start
[ "$(cat "$SHALE_TEST_ARGS")" = "-s
start" ] || fail "SHALE_LOG_FILE is overridden"

# Without a config, and with none of the terminals that the first config looks for. It starts all the same.
mkdir -p "$tmp/share/shale" "$tmp/path"
cp "$(dirname "$SHALE_SESSION_LAUNCHER")/init.lua" "$tmp/share/shale/"
for tool in sh dirname readlink mkdir sed; do ln -s "$(command -v $tool)" "$tmp/path/"; done
said() { rm -f "$SHALE_TEST_ARGS"; PATH="$tmp/path" XDG_CONFIG_HOME="$tmp/config" sh "$bin/shale-session" 2>&1; }
want="shale-session: no terminal is installed. Shale looks for: foot ghostty kitty alacritty konsole xterm"
[ "$(said)" = "$want" ] || fail "no terminal: got $(said)"
[ -e "$SHALE_TEST_ARGS" ] || fail "no start without a terminal"
ln -s "$(command -v sh)" "$tmp/path/xterm"
[ -z "$(said)" ] || fail "xterm is there: got $(said)"
rm "$tmp/path/xterm"
mkdir -p "$tmp/config/shale" && : > "$tmp/config/shale/init.lua"
[ -z "$(said)" ] || fail "an own config: got $(said)"

echo "session log default OK"
