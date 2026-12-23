#!/bin/sh
# SHALE_BIN wrapper for the exit-check meta-test (test/exit_check_contract.sh).
# Runs the real shale (REAL_SHALE_BIN), then misbehaves after it exits:
#   EXIT_FIXTURE_MODE=abort (default)  kill itself with SIGABRT
#   EXIT_FIXTURE_MODE=hang             never exit
"$REAL_SHALE_BIN" "$@"
case "${EXIT_FIXTURE_MODE:-abort}" in
	hang) exec sleep 1000 ;;
	*) kill -ABRT $$ ;;
esac
