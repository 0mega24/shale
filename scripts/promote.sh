#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Install a build into its own folder and make it the next login, or go back to the one before.
# usage: promote.sh BUILD_DIR VERSION | promote.sh --rollback
# $SHALE_INSTALL_ROOT (default ~/.local/opt/shale) holds one folder for each version, and the links
# current and previous. A running session keeps its own folder.
set -euo pipefail
root=${SHALE_INSTALL_ROOT:-$HOME/.local/opt/shale}
keep=3
die() { echo "promote: $*" >&2; exit 1; }
# Rename over the old link, so there is no moment without one.
point() { ln -sfn "$2" "$root/$1.new" && mv -T "$root/$1.new" "$root/$1"; }
current=$(readlink "$root/current" || true)
previous=$(readlink "$root/previous" || true)

if [ "${1:-}" = --rollback ]; then
	[ -n "$previous" ] && [ -x "$root/$previous/bin/shale-session" ] || die "no previous version in $root"
	point current "$previous"
	point previous "$current"
	echo "The next login starts $previous. Before: $current."
	exit 0
fi

[ $# -eq 2 ] || die "usage: $0 BUILD_DIR VERSION | --rollback"
build=$1
if [ "${current#*-}" = "$2" ] && [[ $2 != *-dirty ]]; then
	echo "$current is current already."
	exit 0
fi
version=$(date +%Y%m%d%H%M%S)-$2
new=$root/$version
mkdir -p "$root"
stage=$(mktemp -d "$root/.stage.XXXXXX")
trap 'rm -rf "$stage"' EXIT
# The wraps would install the libraries and headers that are in the binary already.
meson install -C "$build" --no-rebuild --skip-subprojects --destdir "$stage" >/dev/null
session=$(find "$stage" -path '*/bin/shale-session')
prefix=${session%/bin/shale-session}
sed -i "s|${prefix#"$stage"}/bin/shale-session|$root/current/bin/shale-session|" \
	"$prefix/share/wayland-sessions/shale.desktop"
if [ -e "${XDG_CONFIG_HOME:-$HOME/.config}/shale/init.lua" ] || [ -e /etc/xdg/shale/init.lua ]; then
	"$prefix/bin/shale" --check-config || die "the new build rejects your config; nothing changed"
fi
# Start it once without a screen, and let it quit through its own socket. The empty config keeps autostart() away.
# In /tmp, because the path of a socket has a limit of about 100 characters. pixman needs no device.
try=$(mktemp -d /tmp/shale-promote.XXXXXX)
trap 'rm -rf "$stage" "$try"' EXIT
mkdir "$try/shale"
: >"$try/shale/init.lua"
env -u WAYLAND_DISPLAY -u DISPLAY -u DBUS_SESSION_BUS_ADDRESS -u SHALE_SESSION -u SHALE_LOG_FILE PATH="$prefix/bin:$PATH" \
	XDG_RUNTIME_DIR="$try" XDG_CONFIG_HOME="$try" WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 \
	WLR_RENDERER=pixman timeout -k 5 30 "$prefix/bin/shale" -s 'shalec wm -q' >"$try/log" 2>&1 ||
	{ tail -n 20 "$try/log" >&2; die "the new build does not start; nothing changed"; }
mv "$prefix" "$new"
[ -z "$current" ] || point previous "$current"
point current "$version"
echo "The next login starts $version. Before: ${current:-nothing}."

# Keep the newest versions, both links, and each version that a process runs from.
used=$(readlink /proc/[0-9]*/exe 2>/dev/null || true)
find "$root" -mindepth 1 -maxdepth 1 -type d -name '[0-9]*-*' -printf '%T@ %f\n' | sort -rn | tail -n +$((keep + 1)) |
	while read -r _ old; do
		if [ "$old" = "$current" ] || [[ $used == *"$root/$old/"* ]]; then continue; fi
		rm -rf "${root:?}/$old"
		echo "Removed $old."
	done
