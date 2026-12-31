#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# make release VERSION=X.Y.Z: checks what docs/release-checklist.md asks and a program can see, and makes the tag vX.Y.Z only then.
# It pushes nothing. usage: scripts/release.sh VERSION | --check VERSION (for the tag that starts CI) | --notes VERSION
set -euo pipefail
cd "$(dirname "$0")/.."

mode=tag
[[ ${1:-} != --* ]] || { mode=${1#--}; shift; }
version=${1:-}
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+(-rc\.[1-9][0-9]*)?$ ]] || { echo "error: VERSION is X.Y.Z or X.Y.Z-rc.N, not '$version'" >&2; exit 2; }

# The section of this version, without its heading and the empty lines around it.
notes() { awk -v head="## [$version] - " 'index($0, "## [") == 1 { on = index($0, head) == 1; next } on' CHANGELOG.md | sed -e '/./,$!d' | sed -e :a -e '/^\n*$/{$d;N;ba' -e '}'; }
[ "$mode" != notes ] || { notes; exit; }

wrong=0
bad() { echo "not ready: $*" >&2; wrong=1; }
same() { [ "$2" = "$version" ] || bad "$1 has the version '$2'"; }
same meson.build "$(sed -n "s/^  version: '\(.*\)',$/\1/p" meson.build)"
same flake.nix "$(sed -n 's/^ *version = "\(.*\)";$/\1/p' flake.nix)"
grep -qE "^## \[${version//./\\.}\] - [0-9]{4}-[0-9]{2}-[0-9]{2}$" CHANGELOG.md || bad "CHANGELOG.md has no heading '## [$version] - YYYY-MM-DD'"
[ -n "$(notes)" ] || bad "CHANGELOG.md says nothing about $version"
grep -q '^## \[Unreleased\]$' CHANGELOG.md || bad 'CHANGELOG.md has no [Unreleased] for what comes next'
# What a user copies takes this release.
while IFS=: read -r file line tag; do
	tag=${tag/#release is /v}
	[ "$tag" = "v$version" ] || bad "$file:$line names $tag"
done < <(git grep -noE '(\bv|release is )[0-9]+\.[0-9]+\.[0-9]+(-rc\.[0-9]+)?\b' -- README.md docs/first-steps.md docs/index.md docs/install.md)

if [ "$mode" = tag ]; then
	[ -z "$(git status --porcelain)" ] || bad 'the work tree has changes'
	git fetch --quiet --tags origin
	head=$(git rev-parse HEAD)
	[ -n "$(git for-each-ref --contains "$head" refs/remotes/origin/main 'refs/remotes/origin/release/*')" ] || bad "${head:0:8} is not on main or a branch release/* of GitHub"
	! git rev-parse --quiet --verify "refs/tags/v$version" >/dev/null || bad "the tag v$version is there already"
	# The revert gate, on exactly this commit.
	verdict=$(gh api "repos/{owner}/{repo}/commits/$head/check-runs?check_name=verdict&filter=latest" --jq '.check_runs[0] | .conclusion // .status // "not run"') || verdict='not readable'
	[ "$verdict" = success ] || bad "the job verdict of ${head:0:8} is: $verdict"
fi
[ "$wrong" = 0 ] || exit 1
[ "$mode" = tag ] || { echo "ready: v$version"; exit; }
git tag -a "v$version" -m "shale $version"
echo "The tag v$version is on ${head:0:8}, only here so far. To start the last checks and the release page: git push origin v$version"
