#!/bin/sh
# Runs one X11 contract test; on failure runs it once more and prints RETRY <name>, so the retry
# stays visible in the log. Only the Xwayland tests listed in docs/known-issues.md use it:
# their Xwayland stall under load is documented there (shale-t4k). A second failure fails the
# test. A skip (77) is not a failure: it passes through without a retry, so the CI skip gate
# sees one SKIP line.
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
