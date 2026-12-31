#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# scripts/release.sh in a small repo, with a gh that says the verdict: it makes the tag only when nothing is missing, and names each
# thing that is.
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
export HOME=/nonexistent GIT_CONFIG_NOSYSTEM=1 GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@t GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@t
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/bin" "$tmp/repo/scripts" "$tmp/repo/docs"
printf '#!%s\necho "$VERDICT"\n' "$BASH" >"$tmp/bin/gh"
chmod +x "$tmp/bin/gh"
export PATH=$tmp/bin:$PATH VERDICT=success
git init -q --bare -b main "$tmp/github"
cd "$tmp/repo"
git init -q -b main
git remote add origin "$tmp/github"
cp "$ROOT/scripts/release.sh" scripts/

files() { # VERSION TAG: the repo as it is ready for that version, with the tag in the install commands
	printf "project('shale', 'c',\n  version: '%s',\n)\n" "$1" >meson.build
	printf '          version = "%s";\n' "$1" >flake.nix
	printf '# Changelog\n\n## [Unreleased]\n\n## [%s] - 2026-12-25\n\n### Fixed\n\n- One.\n\n## [0.0.9] - 2026-01-01\n\n- Old.\n' "$1" >CHANGELOG.md
	printf 'git clone --branch %s x\nThe current release is %s, new.\n' "$2" "$1" >README.md
	touch docs/first-steps.md docs/install.md
	git add -A
	git commit -q --allow-empty -m "$1"
}
fails() { # TEXT VERSION
	! bash scripts/release.sh "$2" >out 2>&1 || { echo "no error, wanted: $1"; exit 1; }
	grep -qF -- "$1" out || { echo "wanted: $1, got:"; cat out; exit 1; }
	[ "$(git tag)" = "${TAGS:-}" ] || { echo "a tag in spite of: $1"; exit 1; }
}

echo out >.git/info/exclude
files 0.1.0-rc.1 v0.1.0-rc.1
fails 'is not on main or a branch release/*' 0.1.0-rc.1
git push -q origin main
fails "VERSION is X.Y.Z or X.Y.Z-rc.N, not 'v0.1.0'" v0.1.0
fails "meson.build has the version '0.1.0-rc.1'" 0.1.0
fails "flake.nix has the version '0.1.0-rc.1'" 0.1.0
fails "no heading '## [0.1.0] - YYYY-MM-DD'" 0.1.0
fails 'README.md:1 names v0.1.0-rc.1' 0.1.0
fails 'README.md:2 names v0.1.0-rc.1' 0.1.0
for VERDICT in failure in_progress 'not run'; do fails "is: $VERDICT" 0.1.0-rc.1; done
VERDICT=success
touch new
fails 'the work tree has changes' 0.1.0-rc.1
rm new

[ "$(bash scripts/release.sh --notes 0.1.0-rc.1)" = $'### Fixed\n\n- One.' ] || { echo 'the notes are wrong'; exit 1; }
bash scripts/release.sh --check 0.1.0-rc.1 >out
[ -z "$(git tag)" ] || { echo '--check made a tag'; exit 1; }
bash scripts/release.sh 0.1.0-rc.1 >out
[ "$(git cat-file -t v0.1.0-rc.1) $(git rev-parse 'v0.1.0-rc.1^{}')" = "tag $(git rev-parse HEAD)" ] || { echo 'no annotated tag on this commit'; exit 1; }
[ -z "$(git ls-remote --tags origin)" ] || { echo 'it pushed the tag'; exit 1; }
TAGS=v0.1.0-rc.1 fails 'the tag v0.1.0-rc.1 is there already' 0.1.0-rc.1

# A fix on a branch of the release, when main has gone on.
files 0.1.1 v0.1.1
git push -q origin main:release/0.1
bash scripts/release.sh 0.1.1 >out
echo ok
