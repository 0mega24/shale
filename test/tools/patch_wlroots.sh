#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# scripts/patch-wlroots.sh on a wlroots without a .git of its own, as from an archive: the patch is in it after the script, also when it
# was there before, and also when the folder lies in another git repository.
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
export HOME=/nonexistent GIT_CONFIG_NOSYSTEM=1
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_CEILING_DIRECTORIES
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
patch=$ROOT/nix/wlroots-viewport-buffer-scale.patch
side() { sed "1,/^@@/d; /^$1/d; s/^.//" "$patch"; } # the lines before (+) or after (-) the patch
for around in none repository; do
	for before in + -; do
		tree=$tmp/$around$before
		mkdir -p "$tree"/{scripts,nix,subprojects/wlroots/types}
		cp "$ROOT/scripts/patch-wlroots.sh" "$tree/scripts/"
		cp "$patch" "$tree/nix/"
		file=$tree/subprojects/wlroots/types/wlr_compositor.c
		side "$before" >"$file"
		[ "$around" = none ] || git -C "$tree" init -q
		"$tree/scripts/patch-wlroots.sh" 2>"$tmp/out" && side - | cmp - "$file" ||
			{ echo "around it: $around, without the lines $before: $(head -n 3 "$tmp/out")" >&2; failed=1; }
	done
done
echo other >"$file"
! "$tree/scripts/patch-wlroots.sh" 2>/dev/null || { echo "a source that the patch does not fit passes" >&2; failed=1; }
exit "${failed:-0}"
