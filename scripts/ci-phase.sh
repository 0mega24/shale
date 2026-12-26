#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Runs a command and appends its wall time to the CI job summary.
# usage: scripts/ci-phase.sh PHASE command...
set -euo pipefail
phase=$1
shift
start=$SECONDS
status=0
"$@" || status=$?
echo "| $phase | $((SECONDS - start)) s |" >>"${GITHUB_STEP_SUMMARY:-/dev/null}"
exit "$status"
