#!/bin/sh
# A binary with SceneFX and wlroots inside must have the scene code of SceneFX only: the two mix and
# corrupt memory. usage: bundled_symbols.sh SCENEFX.a WLROOTS.a BUILD_DIR
set -eu
export LC_ALL=C
symbols() { nm -g --defined-only --format=posix "$1" | awk 'NF > 3 { print $1, $4 }' | sort -u; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
symbols "$1" >"$tmp/scenefx"
symbols "$2" >"$tmp/wlroots"
status=0
cut -d' ' -f1 "$tmp/scenefx" | sort -u >"$tmp/a"
cut -d' ' -f1 "$tmp/wlroots" | sort -u >"$tmp/b"
if comm -12 "$tmp/a" "$tmp/b" | grep .; then
	echo "both archives define the names above"
	status=1
fi
# Each scene function that SceneFX has is in a binary with the size of SceneFX's. This also finds a
# second wlroots archive in the link.
count=0
for binary in "$3/src/shale" $(find "$3/test" -maxdepth 1 -type f -name 'test_*' -perm -u+x); do
	symbols "$binary" | join - "$tmp/a" | grep '^wlr_scene_' >"$tmp/binary" || continue
	count=$((count + 1))
	if comm -13 "$tmp/scenefx" "$tmp/binary" | grep .; then
		echo "$binary: the scene functions above are not those of SceneFX"
		status=1
	fi
done
[ "$count" -gt 1 ] || { echo "found scene functions in $count binaries: the check is broken"; exit 1; }
echo "$count binaries checked"
exit "$status"
