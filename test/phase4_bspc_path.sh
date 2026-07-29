#!/bin/sh
set -eu

usage() {
	printf '%s\n' "usage: $0 [WRAPPER_DIR]"
	printf '%s\n' "       SHALEC_BIN=/path/to/shalec $0 [WRAPPER_DIR]"
}

case "${1:-}" in
	-h|--help)
		usage
		exit 0
		;;
esac

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
WRAPPER_DIR=${1:-"$ROOT/build/phase4-bspc-path"}
SHALEC=${SHALEC_BIN:-}

if [ -z "$SHALEC" ]; then
	if [ -x "$ROOT/build/shalec/shalec" ]; then
		SHALEC=$ROOT/build/shalec/shalec
	else
		SHALEC=$(command -v shalec || true)
	fi
fi

if [ -z "$SHALEC" ] || [ ! -x "$SHALEC" ]; then
	printf '%s\n' "phase4_bspc_path: cannot find executable shalec" >&2
	printf '%s\n' "set SHALEC_BIN=/path/to/shalec or build the project first" >&2
	exit 1
fi

case "$SHALEC" in
	/*) ;;
	*) SHALEC=$(CDPATH= cd -- "$(dirname -- "$SHALEC")" && pwd)/$(basename -- "$SHALEC") ;;
esac

mkdir -p "$WRAPPER_DIR"
TMP=$WRAPPER_DIR/bspc.tmp.$$
{
	printf '%s\n' '#!/bin/sh'
	printf '%s\n' "exec '$SHALEC' \"\$@\""
} >"$TMP"
chmod 755 "$TMP"
mv "$TMP" "$WRAPPER_DIR/bspc"

printf '%s\n' "created $WRAPPER_DIR/bspc -> $SHALEC"
printf '%s\n' "prepend this before launching shale (e.g. for init.lua binds that shell out to bspc):"
printf '%s\n' "export PATH='$WRAPPER_DIR':\"\$PATH\""
