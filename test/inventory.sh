#!/usr/bin/env bash
# Print every file in test/ and its folders with its class. Exit 1 when a file has no class.
#   registered  named in a meson.build of test/ or src/ (derived, not listed here)
#   helper      sourced, imported or run by a registered test (listed below, with the user)
#   manual      benchmark, TTY or hardware tool, run by hand (listed below)
# Retired files are removed with git rm; they have no class.
set -eu
DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

declare -A CLASS=(
	[clients/client_loop.h]="helper:included by the test clients"
	[clients/wayland_client.h]="helper:included by the Wayland test clients"
	[contract/lib.sh]="helper:sourced by the contract scripts"
	[fixtures/exit_fixture.sh]="helper:run by exit_check_contract.sh"
	[fixtures/shale-screenshot]="helper:run by screenshot_workflow.py"
	[support/stage.py]="helper:imported by the tables in contract/"
	[support/wire.py]="helper:imported by the tables in contract/"
	[lines.h]="helper:included by the unit tests"
	[lsan.supp]="helper:LeakSanitizer suppressions for make sanitize (upstream leaks only)"
	[inventory.sh]="helper:this script (registered as test 'inventory')"
	[desktop_session.py]="helper:imported by screenshot_workflow.py and paint_workflow.py"
	[phase4_bspc_path.sh]="manual:makes a bspc shim for init.lua binds (docs/ipc.md)"
	[phase4_tty_daily_drive_release.sh]="manual:TTY soak with a release build"
	[paint_workflow.py]="manual:optional Paint.NET acceptance with Wine"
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
	# A family of contract scripts names them without the suffix.
	elif [[ $meson_text == *"$name"* || $meson_text == *"'${name%.sh}'"* ]]; then
		c="registered:in a meson.build"
	else
		c="NONE:no class"
		status=1
	fi
	printf '%-36s %-10s %s\n' "$f" "${c%%:*}" "${c#*:}"
done < <(cd "$DIR" && find . -name __pycache__ -prune -o -type f -printf '%P\n' | sort)
exit $status
