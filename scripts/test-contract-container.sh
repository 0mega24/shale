#!/usr/bin/env bash
# Runs `meson test` in a container that can open /dev/udmabuf, for hosts where the user cannot
# (the dev VMs: root:kvm 0660). wlroots allocates software-renderer buffers from that device
# when there is no GPU. The container uses the host /nix and the current dev shell, so run
# this inside `nix develop` (make test-contract-container does).
#   scripts/test-contract-container.sh BUILD_DIR [meson test args...]
set -euo pipefail

build=$1
shift
[ -c /dev/udmabuf ] || { echo "error: /dev/udmabuf is missing on this host" >&2; exit 1; }
command -v docker >/dev/null || { echo "error: docker is not installed" >&2; exit 1; }

env_file=$(mktemp)
trap 'rm -f "$env_file"' EXIT
# Values with newlines do not fit an env file; paths and temp dirs come from the container.
env -0 | python3 -c '
import sys
skip = {b"HOME", b"TMPDIR", b"TEMP", b"TMP", b"TEMPDIR", b"NIX_BUILD_TOP", b"XDG_RUNTIME_DIR",
        b"SHALE_SOCKET", b"WAYLAND_DISPLAY", b"DISPLAY"}
for kv in sys.stdin.buffer.read().split(b"\0"):
    if kv and b"\n" not in kv and kv.partition(b"=")[0] not in skip:
        sys.stdout.buffer.write(kv + b"\n")
' >"$env_file"

exec docker run --rm --device /dev/udmabuf --group-add "$(stat -c %g /dev/udmabuf)" \
	--user "$(id -u):$(id -g)" -v /nix:/nix:ro -v "$PWD:$PWD" -w "$PWD" \
	-e HOME=/tmp -e TMPDIR=/tmp -e WLR_RENDERER_FORCE_SOFTWARE=1 --env-file "$env_file" \
	busybox:1.37 meson test -C "$build" --print-errorlogs "$@"
