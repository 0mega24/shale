#!/bin/sh
# Runs one X11 contract test; on failure runs it once more and prints RETRY <name>, so the retry
# stays visible in the log. Only the X11 group uses it: Xwayland startup is racy under load
# (shale-t4k, docs/known-issues.md). A second failure fails the test.
# Usage: x11_retry.sh <test-name> <program> [args...]
name=$1
shift
"$@" && exit 0
echo "RETRY $name" >&2
exec "$@"
