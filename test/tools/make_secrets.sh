#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Meson writes the whole environment to testlog.txt, so the make targets
# that run meson must drop the secrets first. A fake meson checks planted names, never real values.
# At the end: a build dir of another Meson version is set up again.
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/bin"
cp "$ROOT/Makefile" "$tmp/"
# The Nix build sandbox has no /usr/bin/env.
echo "#!$BASH" >"$tmp/bin/meson"
cat >>"$tmp/bin/meson" <<'FAKE'
[ "$1" != --version ] || { echo "$FAKE_VERSION"; exit; }
if [ "$1" = setup ]; then
	mkdir -p "$3/meson-info"
	echo "\"full\": \"$FAKE_VERSION\"" >"$3/meson-info/meson-info.json"
	[ ! -v FAKE_BROKEN ] || { echo broken >>"$FAKE_CALLS"; exit 1; }
	touch "$3/build.ninja"
fi
[ -v PLANTED_PLAIN ] || echo "PLANTED_PLAIN is gone" >>"$FAKE_LOG"
for name in DOLT_REMOTE_PASSWORD NTFY_TOKEN PLANTED_{TOKEN,PASSWORD,SECRET,KEY}; do
	[ ! -v "$name" ] || echo "meson $1 sees $name" >>"$FAKE_LOG"
done
echo "$1" >>"$FAKE_CALLS"
FAKE
ln -s meson "$tmp/bin/gcovr"
chmod +x "$tmp/bin/meson"
export FAKE_VERSION=1.12.1 FAKE_LOG=$tmp/log FAKE_CALLS=$tmp/calls PATH=$tmp/bin:$PATH PLANTED_PLAIN=x
export DOLT_REMOTE_PASSWORD=x NTFY_TOKEN=x PLANTED_{TOKEN,PASSWORD,SECRET,KEY}=x
unset MAKEFLAGS MAKELEVEL MFLAGS
for target in test test-unit test-contract test-release test-render sanitize sanitize-contract coverage; do
	: >"$FAKE_LOG"
	: >"$FAKE_CALLS"
	make -C "$tmp" DEV= B=build "$target" >"$tmp/out" 2>&1 || { cat "$tmp/out"; exit 1; }
	grep -qx test "$FAKE_CALLS" || { echo "make $target did not run meson test"; exit 1; }
	[ ! -s "$FAKE_LOG" ] || { echo "make $target:"; sort -u "$FAKE_LOG"; exit 1; }
done

# A new Meson refuses the build dir of an older one, so make sets that dir up again, also after a setup that failed.
calls() {
	: >"$FAKE_CALLS"
	env "$@" make -C "$tmp" DEV= B=build build >/dev/null 2>&1 || true
	echo "$* $(paste -sd' ' "$FAKE_CALLS")"
}
{
	calls FAKE_VERSION=1.12.1
	calls FAKE_VERSION=1.13.0 FAKE_BROKEN=1
	calls FAKE_VERSION=1.13.0
	calls FAKE_VERSION=1.13.0
} >"$tmp/setups"
diff "$tmp/setups" - <<'WANT'
FAKE_VERSION=1.12.1 compile
FAKE_VERSION=1.13.0 FAKE_BROKEN=1 broken
FAKE_VERSION=1.13.0 setup compile
FAKE_VERSION=1.13.0 compile
WANT
