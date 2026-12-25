#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# run-session.sh inside another session: the user's config applies, but autostart and idle do not
# run and the outer D-Bus session is not reachable, so a test window cannot disturb the desktop.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
tmp=$(mktemp -d)
pid=""
cleanup() {
	[ -z "$pid" ] || { kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null; } || true
	rm -rf "$tmp"
}
trap cleanup EXIT
fail() { echo "FAIL: $*" >&2; cat "$tmp/log" >&2; exit 1; }

# The config folder is a link, as with a dotfiles repo.
mkdir -p "$tmp/dots/shale" "$tmp/dots/app" "$tmp/home" "$tmp/run"
ln -s "$tmp/dots" "$tmp/home/.config"
chmod 700 "$tmp/run"
echo 'config("window_gap", 33)' >"$tmp/home/.config/shale/look.lua"
cat >"$tmp/home/.config/shale/init.lua" <<EOF
require("look")
autostart("touch $tmp/autostarted")
config("window_gap_inner", os.getenv("DBUS_SESSION_BUS_ADDRESS"):find("outer") and 1 or 2)
os.execute('echo "\$DBUS_SESSION_BUS_ADDRESS" >$tmp/bus')
idle({{timeout_ms = 200, action = "touch $tmp/idled"}})
EOF
unset XDG_CONFIG_HOME DISPLAY SHALE_STREAM
export HOME="$tmp/home" XDG_RUNTIME_DIR="$tmp/run" WAYLAND_DISPLAY=outer
export DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent/outer
export WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1
"$root/scripts/run-session.sh" "$(realpath --relative-to="$root" "$MESON_BUILD_ROOT")" >"$tmp/log" 2>&1 &
pid=$!
i=0
until gap=$("$SHALEC_BIN" config window_gap 2>/dev/null); do
	i=$((i + 1))
	[ "$i" -lt 200 ] || fail "shale did not start"
	sleep 0.05
done
[ "$gap" = 33 ] || fail "the user's config did not load: window_gap $gap"
[ "$("$SHALEC_BIN" config window_gap_inner)" = 2 ] || fail "the outer D-Bus session is reachable"
# Both would run right after the start.
sleep 1
[ -d "$tmp/run/shale-nested/app" ] || fail "the config of other programs is not linked"
[ ! -e "$tmp/autostarted" ] || fail "autostart ran in a nested session"
[ ! -e "$tmp/idled" ] || fail "an idle action ran in a nested session"
bus_alive() {
	DBUS_SESSION_BUS_ADDRESS=$(cat "$tmp/bus") dbus-send --session --print-reply \
		--dest=org.freedesktop.DBus / org.freedesktop.DBus.GetId >/dev/null 2>&1
}
bus_alive || fail "the nested D-Bus session does not answer"
# A signal to the script ends the nested shale and its D-Bus daemon too.
kill "$pid"
wait "$pid" 2>/dev/null || true
pid=""
i=0
while "$SHALEC_BIN" config window_gap >/dev/null 2>&1 || bus_alive; do
	i=$((i + 1))
	[ "$i" -lt 100 ] || fail "the nested shale or its D-Bus daemon outlived the script"
	sleep 0.05
done
# Java Swing windows stay blank without this variable. A value of the user stays.
mkdir -p "$tmp/fake/src"
printf '#!/bin/sh\necho "$_JAVA_AWT_WM_NONREPARENTING" >%s/java\n' "$tmp" >"$tmp/fake/src/shale"
chmod +x "$tmp/fake/src/shale"
for java in "" 0; do
	_JAVA_AWT_WM_NONREPARENTING=$java "$root/scripts/run-session.sh" "$(realpath --relative-to="$root" "$tmp/fake")" >"$tmp/log" 2>&1 ||
		fail "the start with a stand-in for shale failed"
	[ "$(cat "$tmp/java")" = "${java:-1}" ] || fail "Java variable '$java' became '$(cat "$tmp/java")'"
done
echo "run-session nested OK"
