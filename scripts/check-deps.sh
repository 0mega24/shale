#!/usr/bin/env bash
# Report newer versions of wlroots and SceneFX, and whether each wlroots patch is still needed.
# usage: check-deps.sh [--build]
# --build also compiles a release build of HEAD with the newest versions, in a temporary folder.
set -euo pipefail
cd "$(dirname -- "$0")/.."
wrap() { sed -n "s/^$2 = //p" "subprojects/$1.wrap"; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

url=$(wrap wlroots url)
pin=$(wrap wlroots revision)
versions=$(git ls-remote --tags --refs "$url" | sed -nE 's|.*refs/tags/([0-9]+\.[0-9]+\.[0-9]+)$|\1|p' | sort -V)
newest=$(grep "^${pin%.*}\." <<<"$versions" | tail -n 1)
last=$(tail -n 1 <<<"$versions")
if [ "$newest" = "$pin" ]; then echo "wlroots: $pin is the newest ${pin%.*}"; else echo "wlroots: $newest is newer than the pin $pin"; fi
[ "$last" = "$newest" ] || echo "wlroots: $last is a new series and needs a port"

scenefx_pin=$(wrap scenefx revision)
scenefx_main=$(git ls-remote "$(wrap scenefx url)" HEAD | cut -f 1)
if [ "$scenefx_main" = "$scenefx_pin" ]; then
	echo "SceneFX: the pin ${scenefx_pin:0:7} is main"
else
	echo "SceneFX: main is ${scenefx_main:0:7}, the pin is ${scenefx_pin:0:7}"
fi

git init -q "$tmp/wlroots"
for version in "$newest" HEAD; do
	git -C "$tmp/wlroots" fetch -q --depth 1 "$url" "$version"
	git -C "$tmp/wlroots" checkout -q FETCH_HEAD
	name=${version/HEAD/main}
	for patch in "$PWD"/nix/wlroots-*.patch; do
		if git -C "$tmp/wlroots" apply --check "$patch" 2>/dev/null; then
			echo "${patch##*/}: still needed in wlroots $name"
		elif git -C "$tmp/wlroots" apply --reverse --check "$patch" 2>/dev/null; then
			echo "${patch##*/}: is in wlroots $name, so a pin on it drops the patch"
		else
			echo "${patch##*/}: does not apply to wlroots $name; compare by hand"
		fi
	done
done

[ "${1:-}" = --build ] || exit 0
mkdir "$tmp/shale"
git archive HEAD | tar -x -C "$tmp/shale"
cd "$tmp/shale"
sed -i "s/^revision = .*/revision = $newest/" subprojects/wlroots.wrap
sed -i "s/^revision = .*/revision = $scenefx_main/" subprojects/scenefx.wrap
echo "Build with wlroots $newest and SceneFX ${scenefx_main:0:7}"
meson setup build --buildtype=release --force-fallback-for=wlroots-0.20 >/dev/null
# Every error at once: that is the list of what to port.
meson compile -C build --ninja-args=-k0
