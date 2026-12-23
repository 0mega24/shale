#!/usr/bin/env bash
# Fail when a name from docs/removed.md is still in the tree. Arguments are more repos to search.
set -euo pipefail
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
record=$root/docs/removed.md

awk '
	function close_entry() { if (title && !named) { print "removed: " title " has no Names line"; bad = 1 } }
	/^## / { close_entry(); title = substr($0, 4); named = 0; entries++ }
	/^Names: `[^`]+`/ { named = 1 }
	END { close_entry(); if (!entries) { print "removed: no entry"; bad = 1 } exit bad }
' "$record" >&2
names=$(grep '^Names:' "$record" | grep -o '`[^`]*`' | tr -d '`')

found=0
for repo in "$root" "$@"; do
	status=0
	# The record, the changelog and the decisions may name what is gone.
	git -C "$repo" grep -nIF -e "$names" -- . ':!docs/removed.md' ':!CHANGELOG.md' \
		':!docs/roadmap.md' || status=$?
	case $status in
	0) echo "removed: the lines above in $repo name a removed feature (docs/removed.md)" >&2; found=1 ;;
	1) ;;
	*) exit "$status" ;;
	esac
done
[ "$found" = 0 ] || exit 1
echo "removed: OK - no name from docs/removed.md is left"
