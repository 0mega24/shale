#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Runs a command and appends its wall time to the CI job summary.
# usage: [HALF=1] scripts/ci-phase.sh PHASE command...
set -euo pipefail
phase=$1
shift
# Two runners share a big machine. With HALF=1 a job takes only the cores of its own runner, so that no test waits for the other job.
if [ -n "${HALF:-}" ]; then
	half=$(($(nproc) / 2))
	case ${RUNNER_NAME:-} in
	*-big-*-shale-1-*) taskset -cp "0-$((half - 1))" $$ ;;
	*-big-*-shale-2-*) taskset -cp "$half-$((2 * half - 1))" $$ ;;
	esac
fi
start=$SECONDS
status=0
"$@" || status=$?
echo "| $phase | $((SECONDS - start)) s |" >>"${GITHUB_STEP_SUMMARY:-/dev/null}"
exit "$status"
