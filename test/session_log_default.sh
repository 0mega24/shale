#!/bin/sh
# shale-session must log to $XDG_STATE_HOME/shale/shale.log by default, let a caller's -l win,
# and leave the core dump limit alone. Runs the launcher with a stub shale that records its argv.
set -eu

fail() { echo "FAIL: $*" >&2; exit 1; }

: "${SHALE_SESSION_TEMPLATE:?set to contrib/shale-session.in}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
bin="$tmp/bin"
mkdir "$bin"

# Render the template as meson's configure_file does: every @NAME@ becomes a value.
sed 's|@[A-Z_]*@|/nonexistent|g' "$SHALE_SESSION_TEMPLATE" > "$bin/shale-session"
chmod 755 "$bin/shale-session"
cat > "$bin/shale" <<'EOF'
#!/bin/sh
printf '%s\n' "$@" > "$SHALE_TEST_ARGS"
ulimit -c > "$SHALE_TEST_ULIMIT"
EOF
chmod 755 "$bin/shale"

# Keep dbus-run-session out of the test. A raised soft limit makes a change visible.
ulimit -S -c 4096 2>/dev/null || true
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

echo "session log default OK"
