#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# The doc gates of `make quick` must fail on a leftover, on drift in both directions and on an empty
# list. Each case breaks one file in a copy of the tree. The tools must also find a file in a new folder.
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
git -C "$ROOT" rev-parse >/dev/null 2>&1 || { echo "SKIP: not a git checkout"; exit 77; }
tmp=$(mktemp -d)
copies=$(mktemp -d)
trap 'rm -rf "$tmp" "$copies"' EXIT
git -C "$ROOT" ls-files -z | tar -C "$ROOT" --null -T - -c | tar -C "$tmp" -x
cd "$tmp"
unset MAKEFLAGS MAKELEVEL MFLAGS
unset SLICE # the nightly runs this in a part of the tests, and clang-tidy.sh would take that part of its files
export GIT_CONFIG_GLOBAL=/dev/null GIT_DIR=$tmp/.git GIT_WORK_TREE=$tmp
git init -q
git add -A
gates() { make DEV= docs-check >out 2>&1; }
gates || { cat out; echo "the unchanged tree fails"; exit 1; }

name=$(grep -m1 '^Names:' docs/removed.md | cut -d'`' -f2)
here=$(grep -m1 '^Names here:' docs/removed.md | cut -d'`' -f2)
api=docs/configuration.md
script=bench # not with its suffix, or this file would count as a caller
# File, sed script, and the text that the gate must print.
planted() { # in a copy of its own, so that the cases run side by side
	cp -r "$tmp" "$1" && cd "$1"
	export GIT_DIR=$1/.git GIT_WORK_TREE=$1
	sed -i "$3" "$2"
	! cmp -s "$2" "$tmp/$2" || { echo "no change: $2 $3"; exit 1; }
	! gates || { echo "passed with: $2 $3"; exit 1; }
	grep -qF -- "$4" out || { cat out; echo "no '$4' with: $2 $3"; exit 1; }
}
jobs=()
while IFS='@' read -r file script want; do
	(planted "$copies/${#jobs[@]}" "$file" "$script" "$want") &
	jobs+=($!)
done <<CASES
README.md@\$a $name@README.md:
README.md@\$a $here@README.md:
docs/removed.md@0,/^Names:/{/^Names:/d}@has no Names line
docs/removed.md@/^## /d@no entry
src/config/lua_api.c@s/lua_apis\[\] = {/renamed[] = {/@empty: Lua function
src/ipc/parse.c@s/{"scratchpad", SUBJ/{"planted", SUBJ/@undocumented: IPC subject planted
src/ipc/parse.c@s/"-c", "--close"/"-c", "--planted"/@stale: IPC word node --close
src/config/lua_api.c@s/{"autostart", l_autostart/{"planted", l_autostart/@undocumented: Lua function planted
$api@s/^| \`autostart\` |/| \`planted\` |/@stale: Lua function planted
docs/README.md@s/(testing.md)/(review.md)/@docs/testing.md: not in docs/README.md
docs/architecture.md@s/^## Focus rules/## Focus/@docs/roadmap.md: no heading for architecture.md#focus-rules
Makefile@s/$script.py/planted.py/@scripts/$script.py: nothing calls it
docs/ipc.md@s/^| \`-f\`, \`--focus\`/| \`-f\`, \`--planted\`/@stale: IPC word node --planted
docs/demos/look.md@s/\[\`corner.radius\`\]/[\`planted\`]/@corner.radius (docs/settings.md): no demo page shows it
CASES
for job in "${jobs[@]}"; do wait "$job"; done
# Another repo may use the words of `Names here`, and no others.
user=$copies/user
mkdir "$user"
unset GIT_DIR GIT_WORK_TREE
git -C "$user" init -q
echo "$here" >"$user/file"
git -C "$user" add file
scripts/check-removed.sh "$user" || { echo "'$here' is not for shale alone"; exit 1; }
echo "$name" >"$user/file"
! scripts/check-removed.sh "$user" 2>/dev/null || { echo "'$name' passed in another repo"; exit 1; }
export GIT_DIR=$tmp/.git GIT_WORK_TREE=$tmp

# In a new folder: the tables of the reference, then one planted fault for each tool.
mkdir -p src/new src/core/new test/new
git mv src/config/config_schema.c src/config/lua_api.c src/ipc/names.c src/ipc/parse.c src/new
gates || { cat out; echo "the reference does not find its tables in src/new"; exit 1; }
finds() { # the text that the tool must print, the tool
	want=$1
	shift
	! "$@" >out 2>&1 || { echo "passed with a fault in a new folder: $*"; exit 1; }
	grep -qF -- "$want" out || { head -n 40 out; echo "no '$want' from: $*, $(command -v clang-tidy)"; exit 1; }
}
echo '#include <wayland-server-core.h>' >src/core/new/planted.c
echo '#include <wlr/util/box.h>' >src/base/planted.h
printf '#include "ipc/ipc.h"\n#include <lauxlib.h>\nint a = b->WLR_PRIVATE.c;\n' >src/window/planted.c
echo 'true' >test/new/planted.sh
echo "x = dir / name + '.xml'" >test/new/meson.build
printf 'static inline int planted(int a) {\n\tif (a)\n\t\treturn 1;\n\treturn 0;\n}\n' >src/new/planted.h
printf '#include "planted.h"\nint used(void);\nint used(void) {\n\treturn planted(1);\n}\n' >src/new/planted.c
git add -A
for want in src/core/new/planted.c src/base/planted.h src/window/planted.c:{1,2,3}; do
	finds "$want:" make DEV= includes
done
finds src/base/planted.h make DEV= licenses
finds new/planted.sh test/tools/inventory.sh
finds test/new/meson.build test/tools/meson_path_check.sh
# The words and verbs of the style guide, one fault of each kind.
printf 'enum { PLANTED };\nvoid shale_subspace_sync(void) {\n}\nvoid shale_listen(void) {\n}\nstatic void find(void) {\n}\nstruct shale_sections {\n\tint a;\n};\n' >src/new/words.c
git add -A
for want in 'PLANTED: a value' 'shale_subspace_sync: not "sync"' 'shale_listen: a public' 'find: a static' 'shale_sections: not "section"'; do
	finds "src/new/words.c: $want" make DEV= names
done
# The lint, on a tree with this one file: the whole tree needs a build and minutes.
# Outside the dev shell clang-tidy may be missing, or be one of the system that is too old for a key of .clang-tidy.
if ! clang-tidy --config='{ExcludeHeaderFilterRegex: a}' --dump-config >/dev/null 2>&1; then
	echo "no clang-tidy that knows the keys of .clang-tidy: the lint is not checked"
	exit 0
fi
[[ $(clang-tidy --dump-config 2>&1) != *"Error parsing"* ]] || { echo "clang-tidy cannot read .clang-tidy"; exit 1; }
git rm -rqf --cached .
git add src/new/planted.[ch]
echo "[{\"directory\": \"$tmp\", \"file\": \"src/new/planted.c\", \"command\": \"cc -c src/new/planted.c\"}]" >compile_commands.json
finds src/new/planted.h: scripts/clang-tidy.sh . --checks=-clang-analyzer-*
# A pull request that changes only the header: the file that includes it is read, another is not.
echo 'int other(void) { if (1) return 1; return 0; }' >src/new/other.c
mkdir build
cat >build/build.ninja <<'NINJA'
rule cc
  command = cc -MD -MF $out.d -c $in -o $out
  depfile = $out.d
  deps = gcc
build planted.o: cc ../src/new/planted.c
build other.o: cc ../src/new/other.c
NINJA
ninja -C build >out 2>&1 || { cat out; exit 1; }
mv compile_commands.json build
git add src/new/other.c
git -c user.name=t -c user.email=t@t commit -qm base
finds src/new/other.c: scripts/clang-tidy.sh build --checks=-clang-analyzer-*
scripts/clang-tidy.sh build --changed-since=HEAD --checks=-clang-analyzer-* || { echo "read a file without a change"; exit 1; }
echo >>src/new/planted.h
finds src/new/planted.h: scripts/clang-tidy.sh build --changed-since=HEAD --checks=-clang-analyzer-*
! grep -q other.c out || { cat out; echo "read a file without the header"; exit 1; }
