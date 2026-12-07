#!/usr/bin/env bash
# CI gate: every flag in docs/ipc.md's per-subject flag tables must have a
# matching literal in the corresponding parse_<subject>() in src/ipc/parse.c.
# Phase 3 deliverable (the archived project notes): "CI script that parses docs/ipc.md's
# subject/verb tables and fails the build if the parser doesn't cover every
# declared row." Scope is the six subjects documented as markdown flag
# tables (node/desktop/monitor/query/rule/wm); config/scratchpad/easymotion/
# subscribe are documented as usage examples, not flag tables, and have no
# row shape to check.
set -euo pipefail

DOC="${1:-docs/ipc.md}"
SRC="${2:-src/ipc/parse.c}"

if [ ! -f "$DOC" ]; then
	echo "verb-coverage: cannot read $DOC" >&2
	exit 1
fi
if [ ! -f "$SRC" ]; then
	echo "verb-coverage: cannot read $SRC" >&2
	exit 1
fi

subjects="node desktop monitor query rule wm"
fail=0

func_for() {
	case "$1" in
		node) echo parse_node ;;
		desktop) echo parse_desktop ;;
		monitor) echo parse_monitor ;;
		query) echo parse_query ;;
		rule) echo parse_rule ;;
		wm) echo parse_wm ;;
	esac
}

for subject in $subjects; do
	func="$(func_for "$subject")"

	section="$(awk -v pat="### \`${subject}\`" '
		index($0, pat) { grab = 1; next }
		grab && index($0, "### ") == 1 { grab = 0 }
		grab { print }
	' "$DOC")"

	if [ -z "$section" ]; then
		echo "verb-coverage: no '### \`${subject}\`' section found in $DOC" >&2
		fail=1
		continue
	fi

	body="$(awk -v pat="static bool ${func}(" '
		index($0, pat) { grab = 1 }
		grab { print }
		grab && /^}/ { exit }
	' "$SRC")"

	if [ -z "$body" ]; then
		echo "verb-coverage: could not find ${func}() in $SRC" >&2
		fail=1
		continue
	fi

	flags="$(printf '%s\n' "$section" \
		| grep -E '^\| `-' \
		| awk -F'|' '{print $2}' \
		| grep -oE '`[^`]+`' \
		| tr -d '`')"

	if [ -z "$flags" ]; then
		echo "verb-coverage: no flag rows parsed out of the '${subject}' table in $DOC" >&2
		fail=1
		continue
	fi

	while IFS= read -r flag; do
		[ -z "$flag" ] && continue
		# A here-string, not a pipe: grep -q exits early and pipefail would count printf's SIGPIPE.
		if ! grep -qF "\"$flag\"" <<<"$body"; then
			echo "verb-coverage: ${subject} flag '${flag}' (docs/ipc.md) has no matching literal in ${func}() in $SRC" >&2
			fail=1
		fi
	done <<< "$flags"
done

if [ "$fail" -ne 0 ]; then
	echo "verb-coverage: FAILED" >&2
	exit 1
fi

echo "verb-coverage: OK - every docs/ipc.md node/desktop/monitor/query/rule/wm flag row has a parser match"
