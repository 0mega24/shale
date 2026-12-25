#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Print every file in test/ and its folders with its class. Exit 1 when a file has no class.
#   registered  named in a meson.build of test/ or src/ (derived, not listed here)
#   helper      imported or run by a registered test (listed below, with the user)
# Retired files are removed with git rm; they have no class.
set -eu
DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)

declare -A CLASS=(
	[clients/client_loop.h]="helper:included by the test clients"
	[clients/wayland_client.h]="helper:included by the Wayland test clients"
	[support/stage.py]="helper:imported by the tables in contract/"
	[support/overview_stage.py]="helper:imported by the Overview tests"
	[support/stream.py]="helper:imported by the stream tests"
	[support/wire.py]="helper:imported by the tables in contract/"
	[touches]="helper:read by scripts/pick-tests.py"
	[unit/lines.h]="helper:included by the unit tests"
	[support/lsan.supp]="helper:LeakSanitizer suppressions for make sanitize (upstream leaks only)"
	[tools/inventory.sh]="helper:this script (registered as test 'inventory')"
)

# Strip comment lines so a mention in a comment does not count as registered.
meson_text=$(grep -rhv --include=meson.build '^[[:space:]]*#' "$DIR" "$DIR/../src")
status=0
while read -r f; do
	name=${f##*/}
	if [ -n "${CLASS[$f]:-}" ]; then
		c=${CLASS[$f]}
	elif [ "$name" = meson.build ]; then
		c="helper:build file"
	elif [[ $meson_text == *"$name"* ]]; then
		c="registered:in a meson.build"
	else
		c="NONE:no class"
		status=1
	fi
	printf '%-36s %-10s %s\n' "$f" "${c%%:*}" "${c#*:}"
done < <(cd "$DIR" && find . -name __pycache__ -prune -o -type f -printf '%P\n' | sort)
exit $status
