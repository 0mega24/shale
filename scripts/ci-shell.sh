#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# The dev shell as two images, for a machine without Nix: it mounts them, which takes no time, where unpacking 5 GB takes minutes.
# usage: ci-shell.sh pack DIR [lint]   with Nix: makes DIR/build (what a build and a test need), or DIR/lint (the tools of make lint)
#        ci-shell.sh enter DIR         mounts what is there, and gives the shell to the next steps of the job
set -euo pipefail

pack() {
	local shell part=$1/${2:-build}
	mkdir -p "$part"
	shell=$(nix build --no-link --print-out-paths .#devShells.x86_64-linux.default.inputDerivation)
	# These two bring two versions of clang, half of it all.
	nix-store --query --references "$shell" | grep -vxF "$shell" | grep -v -e -clang-tools- -e -include-what-you-use- |
		xargs nix-store --query --requisites | sort -u >"$part/paths"
	if [ "${2:-}" = lint ]; then
		nix-store --query --requisites "$shell" | grep -vxF "$shell" | sort -u | comm -23 - "$part/paths" >"$part/rest"
		mv "$part/rest" "$part/paths"
	else
		nix print-dev-env >"$part/env.sh"
	fi
	# Level 15 is a tenth smaller and takes five times as long.
	# shellcheck disable=SC2016
	nix shell --inputs-from . nixpkgs#squashfsTools -c bash -c 'mapfile -t paths <"$1/paths"
		mksquashfs "${paths[@]}" "$1/store.sqfs" -noappend -comp zstd -Xcompression-level 6 -b 256K -no-xattrs -all-root -no-progress -quiet' - "$part"
	ls -l "$part"
}

enter() {
	local dirs=() part
	for part in build lint; do
		if [ -e "$1/$part/store.sqfs" ] && [ ! -e /nix/var/nix/db ]; then # not where Nix itself is
			sudo mkdir -p "/nix/$part" /nix/store
			sudo mount -t squashfs -o loop,ro "$1/$part/store.sqfs" "/nix/$part"
			dirs+=("/nix/$part")
		fi
	done
	case ${#dirs[@]} in
	0) ;;
	1) sudo mount --bind "${dirs[0]}" /nix/store ;;
	*) sudo mount -t overlay overlay -o "lowerdir=${dirs[0]}:${dirs[1]}" /nix/store ;;
	esac
	# What the shell sets, but for the folders that belong to this one process.
	# shellcheck disable=SC2016
	python3 - "$1/build/env.sh" <<'E'
import os
import re
import subprocess
import sys
told = subprocess.run(['bash', '-c', 'source "$1" >/dev/null 2>&1; env -0', '-', sys.argv[1]], capture_output=True, text=True, check=True).stdout
new = dict(line.split('=', 1) for line in told.split('\0') if line)
skip = re.compile(r'(GITHUB|RUNNER|BASH)_|TE?MP|NIX_BUILD_TOP$|(OLD)?PWD$|HOME$|SHLVL$|_$')
with open(os.environ['GITHUB_PATH'], 'a') as path:
    print(new.pop('PATH').removesuffix(':' + os.environ['PATH']), file=path)
with open(os.environ['GITHUB_ENV'], 'a') as env:
    for name, value in new.items():
        if not skip.match(name) and os.environ.get(name) != value:
            print(f'{name}<<END-OF-VALUE\n{value}\nEND-OF-VALUE', file=env)
    print('CC=ccache gcc', file=env)
E
}

case ${1:-} in
pack) pack "$2" "${3:-}" ;;
enter) enter "$2" ;;
*) sed -n '3,6p' "$0" >&2 && exit 2 ;;
esac
