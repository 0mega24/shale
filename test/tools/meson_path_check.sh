#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Regression for shale-bf9.11: `dir / name + '.xml'` is `(dir / name) + '.xml'`, a plain string.
# Meson then rejects a wrap subproject path (sandbox violation), so the fallback build fails.
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
if grep -rnE --include=meson.build "/ [A-Za-z_][A-Za-z0-9_.]*(\([^()]*\))? \+ '" \
	"$ROOT"/meson.build "$ROOT"/{src,shalec,test}; then
	echo "parenthesize the file name: dir / (name + '.ext')" >&2
	exit 1
fi
