#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Fail when a name from docs/removed.md is still in the tree. Arguments are more repos to search, for all
# names but those of a `Names here` line.
set -euo pipefail
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
record=$root/docs/removed.md

awk '
	function close_entry() { if (title && !named) { print "removed: " title " has no Names line"; bad = 1 } }
	/^## / { close_entry(); title = substr($0, 4); named = 0; entries++ }
	/^Names( here)?: `[^`]+`/ { named = 1 }
	END { close_entry(); if (!entries) { print "removed: no entry"; bad = 1 } exit bad }
' "$record" >&2
names=$(grep '^Names:' "$record" | grep -o '`[^`]*`' | tr -d '`')
here=$(grep '^Names here:' "$record" | grep -o '`[^`]*`' | tr -d '`' || true)

found=0
for repo in "$root" "$@"; do
	status=0
	searched=$names
	[ "$repo" != "$root" ] || searched+=${here:+$'\n'$here}
	# The record, the changelog and the decisions may name what is gone.
	git -C "$repo" grep -nIF -e "$searched" -- . ':!docs/removed.md' ':!CHANGELOG.md' \
		':!docs/roadmap.md' || status=$?
	case $status in
	0) echo "removed: the lines above in $repo name a removed feature (docs/removed.md)" >&2; found=1 ;;
	1) ;;
	*) exit "$status" ;;
	esac
done
[ "$found" = 0 ] || exit 1
echo "removed: OK - no name from docs/removed.md is left"
