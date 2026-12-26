#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# make promote and make rollback in a temporary folder: links, refusals and what is kept.
# usage: promote.sh BUILD_DIR
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
build=$1
tmp=$(mktemp -d)
trap 'kill "$running" 2>/dev/null || true; rm -rf "$tmp"' EXIT
running=
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config SHALE_INSTALL_ROOT=$tmp/opt
mkdir -p "$XDG_CONFIG_HOME/shale"
fail() { echo "FAIL: $*"; exit 1; }
promote() { bash "$ROOT/scripts/promote.sh" "$build" "$1" >"$tmp/out" 2>&1; }
rollback() { bash "$ROOT/scripts/promote.sh" --rollback >"$tmp/out" 2>&1; }
# links CURRENT PREVIOUS: the version that each link names, '' for no link.
links() {
	local now
	now="$(readlink "$tmp/opt/current" || true) $(readlink "$tmp/opt/previous" || true)"
	[[ $now == ${1:+*-$1}\ ${2:+*-$2} ]] || fail "links are '$now', want '$1' and '$2': $(cat "$tmp/out")"
}

! rollback || fail "a rollback with nothing installed passed"
echo 'config("border_width", 3)' >"$XDG_CONFIG_HOME/shale/init.lua"
promote one || fail "promote one: $(cat "$tmp/out")"
links one ""
for file in shale shalec shale-session shale-doctor shale-keys; do
	[ -x "$tmp/opt/current/bin/$file" ] || fail "no $file"
done
grep -qF "Exec=\"$tmp/opt/current/bin/shale-session\"" "$tmp/opt/current/share/wayland-sessions/shale.desktop" ||
	fail "the login entry does not start current"
! rollback || fail "a rollback with no previous version passed"
links one ""

promote two || fail "promote two"
links two one
promote two || fail "promote two again"
links two one
rollback || fail "rollback"
links one two
rollback || fail "rollback of the rollback"
links two one

# A dirty tree has one name for many builds, so it is never "current already".
promote x-dirty && links x-dirty two || fail "promote dirty"
first=$(readlink "$tmp/opt/current")
sleep 1
promote x-dirty && links x-dirty x-dirty || fail "promote dirty again"
[ "$first" = "$(readlink "$tmp/opt/previous")" ] || fail "the second dirty build is not a new version"
rm -rf "$tmp/opt"
promote one && promote two && links two one || fail "start again"

echo 'config("no_such_key", 3)' >"$XDG_CONFIG_HOME/shale/init.lua"
! promote bad || fail "a config that the new build rejects passed"
grep -q no_such_key "$tmp/out" || fail "the refusal does not name the key"
links two one
[ "$(find "$tmp/opt" -mindepth 1 -maxdepth 1 -type d | wc -l)" -eq 2 ] || fail "the refused build left a folder"

# A build that does not start: this env stands for a shale that exits with an error.
echo 'config("border_width", 3)' >"$XDG_CONFIG_HOME/shale/init.lua"
mkdir "$tmp/fake"
printf '#!/bin/sh\nexit 1\n' >"$tmp/fake/env"
chmod +x "$tmp/fake/env"
! PATH=$tmp/fake:$PATH promote broken || fail "a build that does not start passed"
grep -q "does not start" "$tmp/out" || fail "the refusal does not say why: $(cat "$tmp/out")"
links two one
[ "$(find "$tmp/opt" -mindepth 1 -maxdepth 1 -type d | wc -l)" -eq 2 ] || fail "the build that does not start left a folder"

# No config: the session has the built-in one. Old versions go, but not one that runs.
rm "$XDG_CONFIG_HOME/shale/init.lua"
one=$(readlink -f "$tmp/opt/previous")
cp "$(readlink -f "$(command -v sleep)")" "$one/bin/sleep"
"$one/bin/sleep" 60 &
running=$!
for version in three four five six; do
	promote "$version" || fail "promote $version: $(cat "$tmp/out")"
done
links six five
kept=$(find "$tmp/opt" -mindepth 1 -maxdepth 1 -type d | sed 's/.*-//' | sort | tr '\n' ' ')
[ "$kept" = "five four one six " ] || fail "kept: $kept"
echo "promote and rollback OK"
