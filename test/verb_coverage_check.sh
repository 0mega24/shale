#!/usr/bin/env bash
# Regression for shale-9lp: verb coverage must pass when each parser body is much larger than a
# pipe write, so grep -q exits before the writer is done (SIGPIPE under pipefail).
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
awk 'BEGIN { pad = "x"; while (length(pad) < 1048576) pad = pad pad }
	/^static bool parse_/ { in_fn = 1 }
	in_fn && /^}/ { print "/* " pad " */"; in_fn = 0 }
	{ print }' "$ROOT/src/ipc/parse.c" >"$tmp/parse.c"
bash "$ROOT/scripts/check-ipc-verb-coverage.sh" "$ROOT/docs/ipc.md" "$tmp/parse.c"
