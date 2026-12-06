#!/bin/sh
# Runs one X11 contract test; on failure runs it once more and prints RETRY <name>, so the retry
# stays visible in the log. Only contract_xwayland, contract_xwayland_startup and
# x11_tool_input_render use it: their Xwayland stall under load is documented (shale-t4k, docs/known-issues.md). A second
# failure fails the test. A skip (77) is not a failure: it passes through without a retry, so
# the CI skip gate sees one SKIP line.
# Usage: x11_retry.sh <test-name> <program> [args...]
name=$1
shift
status=0
"$@" || status=$?
if [ "$status" -eq 0 ] || [ "$status" -eq 77 ]; then
	exit "$status"
fi
echo "RETRY $name" >&2
exec "$@"
