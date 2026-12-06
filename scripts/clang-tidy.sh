#!/usr/bin/env bash
# Runs clang-tidy (.clang-tidy) on every tracked C file, one process per file, all cores.
# usage: scripts/clang-tidy.sh BUILD_DIR [--changed-since=REF] [clang-tidy options...]
# --changed-since limits the run to the C files that differ from REF (a pull request).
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
# One file per process: tree.c alone takes most of the analyzer time.
{
	if [ -n "$since" ]; then
		git diff -z --name-only --diff-filter=d "$since" -- 'src/*.c' 'shalec/*.c' 'test/*.c'
	else
		git ls-files -z -- 'src/*.c' 'shalec/*.c' 'test/*.c'
	fi
} |
	xargs -0r -n 1 -P "$(nproc)" clang-tidy --quiet -p "$build_dir" "${extra[@]}" "$@" 2>&1 |
	{ grep -v -E '^[0-9]+ warnings? (and [0-9]+ errors? )?generated\.$' || true; }
