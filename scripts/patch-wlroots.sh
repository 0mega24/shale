#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Apply the one wlroots patch to the source of the wrap, unless it is in already. meson.build runs it at each configure.
# When a new pin has the fix (make check-deps), delete the patch and what uses it.
set -eu
cd "$(dirname -- "$0")/../subprojects"
# A wlroots from an archive has no .git. Without this, git takes the repository around shale for it.
GIT_CEILING_DIRECTORIES=$(pwd -P)
export GIT_CEILING_DIRECTORIES
cd wlroots
patch=../../nix/wlroots-viewport-buffer-scale.patch
git apply --reverse --check "$patch" 2>/dev/null || git apply "$patch"
