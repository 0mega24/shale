#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Apply the one wlroots patch to the source of the wrap. meson.build runs it at each configure.
# When a new pin has the fix, git apply fails: delete the patch and what uses it.
set -eu
cd "$(dirname -- "$0")/../subprojects/wlroots"
patch=../../nix/wlroots-viewport-buffer-scale.patch
if git diff --quiet; then
	git apply "$patch"
else
	# Changed since the checkout: only this patch may be in it.
	git apply --reverse --check "$patch"
fi
