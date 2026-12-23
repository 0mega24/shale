#!/bin/sh
# usage: separate-wlroots.sh SCENEFX.a WLROOTS.a OUT.a
# SceneFX replaces wlr_scene.c of wlroots and has copies of some helpers, all under the same names. In
# one static binary the archive order would decide which one wins, and a mix corrupts memory. OUT.a is
# wlroots without wlr_scene.c, so every call of it reaches SceneFX, and with each other shared name
# renamed to wlroots_NAME. test/tools/bundled_symbols.sh checks the result.
set -eu
export LC_ALL=C
names() { nm -g --defined-only --format=posix "$1" | awk 'NF > 2 { print $1 }' | sort -u; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$2" "$tmp/wlroots.a"
ar d "$tmp/wlroots.a" types_scene_wlr_scene.c.o
names "$1" >"$tmp/scenefx"
names "$tmp/wlroots.a" >"$tmp/wlroots"
comm -12 "$tmp/scenefx" "$tmp/wlroots" | awk '{ print $1, "wlroots_" $1 }' >"$tmp/map"
if grep '^\(wlr_\)\?scene_' "$tmp/map" >&2; then
	echo "wlroots still defines the scene names above: a new pin moved them to another object" >&2
	exit 1
fi
objcopy --redefine-syms="$tmp/map" "$tmp/wlroots.a" "$3"
