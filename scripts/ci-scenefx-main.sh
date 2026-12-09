#!/usr/bin/env bash
# Builds shale against SceneFX main and runs the unit suite. Run it in the Nix dev shell.
# The shell's pinned SceneFX is hidden from pkg-config, so meson.build takes the wrap fallback.
# CI only: it rewrites subprojects/scenefx.wrap in the checkout.
# usage: scripts/ci-scenefx-main.sh [BUILD_DIR]
set -euo pipefail
dir=${1:-build-scenefx-main}
# The subproject's -I comes before the shell's -isystem, so its headers win.
PKG_CONFIG_PATH=$(tr : '\n' <<<"$PKG_CONFIG_PATH" | grep -v scenefx | paste -sd :)
export PKG_CONFIG_PATH
sed -i 's/^revision = .*/revision = main/' subprojects/scenefx.wrap
rm -rf subprojects/scenefx
meson setup "$dir" -Dscenefx:examples=false
git -C subprojects/scenefx log -1 --format='SceneFX main: %H %s'
meson compile -C "$dir"
meson test -C "$dir" --print-errorlogs --suite shale:unit
