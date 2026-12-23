#!/usr/bin/env bash
# The doc gates of `make quick` must fail on a leftover, on drift in both directions and on an empty
# list. Each case breaks one file in a copy of the tree.
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
git -C "$ROOT" rev-parse >/dev/null 2>&1 || { echo "SKIP: not a git checkout"; exit 77; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
git -C "$ROOT" ls-files -z | tar -C "$ROOT" --null -T - -c | tar -C "$tmp" -x
cd "$tmp"
unset MAKEFLAGS MAKELEVEL MFLAGS
export GIT_CONFIG_GLOBAL=/dev/null GIT_DIR=$tmp/.git GIT_WORK_TREE=$tmp
git init -q
git add -A
gates() { make DEV= docs-check >out 2>&1; }
gates || { cat out; echo "the unchanged tree fails"; exit 1; }

name=$(grep -m1 '^Names:' docs/removed.md | cut -d'`' -f2)
api=docs/configuration-and-features.md
script=bench # not with its suffix, or this file would count as a caller
# File, sed script, and the text that the gate must print.
while IFS='@' read -r file script want; do
	cp "$file" saved
	sed -i "$script" "$file"
	! cmp -s "$file" saved || { echo "no change: $file $script"; exit 1; }
	! gates || { echo "passed with: $file $script"; exit 1; }
	grep -qF -- "$want" out || { cat out; echo "no '$want' with: $file $script"; exit 1; }
	mv saved "$file"
done <<CASES
README.md@\$a $name@README.md:
docs/removed.md@0,/^Names:/{/^Names:/d}@has no Names line
docs/removed.md@/^## /d@no entry
src/ipc/names.c@s/ipc_event_types\[\] = {/renamed[] = {/@empty: IPC event
src/ipc/names.c@s/"node_swap"/"node_planted"/@undocumented: IPC event node_planted
src/ipc/parse.c@s/strcmp(subj, "scratchpad")/strcmp(subj, "planted")/@undocumented: IPC subject planted
src/config/lua_api.c@s/{"autostart", l_autostart/{"planted", l_autostart/@undocumented: Lua function planted
$api@s/^| \`autostart\` |/| \`planted\` |/@stale: Lua function planted
docs/ipc.md@s/^idle_state dim/planted dim/@stale: IPC event planted
docs/README.md@s/(testing.md)/(review.md)/@docs/testing.md: not in docs/README.md
docs/architecture.md@s/^## Focus rules/## Focus/@docs/roadmap.md: no heading for architecture.md#focus-rules
Makefile@s/$script.py/planted.py/@scripts/$script.py: nothing calls it
docs/ipc.md@s/^| \`-f\`, \`--focus\`/| \`-f\`, \`--planted\`/@stale: IPC word node --planted
CASES
