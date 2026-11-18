#!/usr/bin/env bash
# Runs clang-tidy (.clang-tidy) on every tracked C file, one process per file, all cores.
# usage: scripts/clang-tidy.sh BUILD_DIR [clang-tidy options...]
# BUILD_DIR must be compiled: the generated protocol headers must exist.
set -euo pipefail

[ "$#" -ge 1 ] || { echo "usage: $0 BUILD_DIR [clang-tidy options...]" >&2; exit 2; }
build_dir=$1
shift
# The Nix cc-wrapper adds include paths through NIX_CFLAGS_COMPILE. They are not in
# compile_commands.json, so clang-tidy gets them as extra arguments.
extra=()
for a in ${NIX_CFLAGS_COMPILE:-}; do
	extra+=("--extra-arg=$a")
done
# One file per process: tree.c alone takes most of the analyzer time.
git ls-files -z -- 'src/*.c' 'shalec/*.c' 'test/*.c' |
	xargs -0 -n 1 -P "$(nproc)" clang-tidy --quiet -p "$build_dir" "${extra[@]}" "$@" 2>&1 |
	{ grep -v -E '^[0-9]+ warnings? (and [0-9]+ errors? )?generated\.$' || true; }
