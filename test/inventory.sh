#!/usr/bin/env bash
# Print every top-level file in test/ with its class. Exit 1 when a file has no class.
#   registered  named in test/meson.build (derived, not listed here)
#   helper      sourced, imported or run by a registered test (listed below, with the user)
#   manual      benchmark, TTY or hardware tool, run by hand (listed below)
# Retired files are removed with git rm; they have no class.
set -eu
DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

declare -A CLASS=(
	[meson.build]="helper:build file"
	[lsan.supp]="helper:LeakSanitizer suppressions for ./dev sanitize (upstream leaks only)"
	[inventory.sh]="helper:this script (registered as test 'inventory')"
	[desktop_session.py]="helper:imported by screenshot_workflow.py and paint_workflow.py"
	[phase4_bspc_path.sh]="manual:makes a bspc shim for init.lua binds (docs/ipc.md)"
	[phase4_tty_daily_drive_release.sh]="manual:TTY soak with a release build; wrapped by perf_capture_release.sh"
	[phase4_xephyr_smoke.sh]="manual:needs Xephyr, xdotool and a host display"
	[tty_smoke.sh]="manual:real TTY session smoke"
	[tty_smoke_demo.sh]="manual:scripted input for tty_smoke.sh --demo"
	[baseline_sample.sh]="manual:RSS and CPU sampler for compositor comparison"
	[memory_baseline.sh]="manual:memory baseline run"
	[perf_capture_release.sh]="manual:perf and massif capture on a TTY"
	[performance_churn.py]="manual:map and unmap memory benchmark, needs GPU"
	[performance_compare.py]="manual:Shale and SwayFX damage benchmark"
	[phase1_three_windows_rss.sh]="manual:RSS guard with three windows"
	[phase2_open_close_rss.sh]="manual:RSS growth over 100 open and close cycles"
	[paint_workflow.py]="manual:optional Paint.NET acceptance with Wine"
)

# Strip comment lines so a mention in a comment does not count as registered.
meson_text=$(grep -v '^[[:space:]]*#' "$DIR/meson.build")
status=0
for path in "$DIR"/*; do
	[ -f "$path" ] || continue
	f=${path##*/}
	if [ -n "${CLASS[$f]:-}" ]; then
		c=${CLASS[$f]}
	elif grep -qF "$f" <<<"$meson_text"; then
		c="registered:in test/meson.build"
	else
		c="NONE:no class"
		status=1
	fi
	printf '%-36s %-10s %s\n' "$f" "${c%%:*}" "${c#*:}"
done
exit $status
