#!/bin/sh
# Prefer the system runtime; use an existing Nix libtiff if its JBIG dependency is broken.
set -eu

if /usr/bin/ghostty --version >/dev/null 2>&1; then
    exec /usr/bin/ghostty "$@"
fi

for library_dir in /nix/store/*-libtiff-*/lib; do
    [ -e "$library_dir/libtiff.so.6" ] || continue
    if /usr/lib/ld-linux-x86-64.so.2 --library-path "$library_dir" /usr/bin/ghostty --version >/dev/null 2>&1; then
        exec /usr/lib/ld-linux-x86-64.so.2 --library-path "$library_dir" /usr/bin/ghostty "$@"
    fi
done

printf '%s\n' 'Ghostty cannot start. Check its system dependencies with: ghostty --version' >&2
exit 1
