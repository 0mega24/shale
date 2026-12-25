#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Runs clang-tidy (.clang-tidy) on every tracked C file, one process per file, all cores.
# usage: scripts/clang-tidy.sh BUILD_DIR [--changed-since=REF] [clang-tidy options...]
# --changed-since limits the run to the C files that differ from REF (a pull request), and to those that
# include a header that differs: ninja knows from the last build which they are.
# With SLICE=2/3 in the environment it takes the second third of the files.
# BUILD_DIR must be compiled: the generated protocol headers must exist.
set -euo pipefail

[ "$#" -ge 1 ] || { echo "usage: $0 BUILD_DIR [clang-tidy options...]" >&2; exit 2; }
build_dir=$1
shift
since=
case "${1:-}" in --changed-since=*) since=${1#*=}; shift ;; esac
# The Nix cc-wrapper adds include paths through NIX_CFLAGS_COMPILE. They are not in
# compile_commands.json, so clang-tidy gets them as extra arguments.
extra=()
for a in ${NIX_CFLAGS_COMPILE:-}; do
	extra+=("--extra-arg=$a")
done
changed() { # c or h
	git diff --name-only --diff-filter=d "$since" -- "src/*.$1" "shalec/*.$1" "test/*.$1"
}
files=$(git ls-files -- 'src/*.c' 'shalec/*.c' 'test/*.c')
if [ -n "$since" ]; then
	since=$(git merge-base "$since" HEAD)
	files=$(changed c)
	headers=$(changed h)
	if [ -n "$headers" ]; then
		# For each object: a line with its name, then its source and all it includes, from the build folder.
		files+=$'\n'$(ninja -C "$build_dir" -t deps | awk '
			NR == FNR { header[$1]; next }
			/^[^ ]/ { source = ""; next }
			{ sub(/^ +(\.\.\/)*/, "") }
			source == "" { source = $0 }
			$0 in header { print source }' <(echo "$headers") -)
	fi
	files=$(sort -u <<<"$files" | sed '/^$/d')
fi
files=$(awk -v slice="${SLICE:-1/1}" 'BEGIN { split(slice, part, "/") } NR % part[2] == part[1] % part[2]' <<<"$files")
# One file per process: tree.c alone takes most of the analyzer time.
printf %s "$files" |
	xargs -d '\n' -r -n 1 -P "$(nproc)" clang-tidy --quiet -p "$build_dir" "${extra[@]}" "$@" 2>&1 |
	{ grep -v -E '^[0-9]+ warnings? (and [0-9]+ errors? )?generated\.$' || true; }
