#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Runs one test with its own /tmp and network, so that tests that run at once, also those of another
# checkout or CI job, do not share X displays: X listens on files in /tmp and on abstract sockets,
# which belong to the network namespace. No PID namespace: tests read /proc, and a CI container may
# not mount a new one. If a namespace cannot be made, the test fails.
set -eu
ulimit -S -c 0 # a test that aborts on purpose must not wait for its core dump
export TMPDIR=/tmp
# The mount needs a capability. setpriv drops it again, so file permissions count for the test.
# shellcheck disable=SC2016 # the inner shell expands "$@"
exec unshare --user --map-current-user --keep-caps --mount --net bash -euc '
	mount -t tmpfs -o mode=1777 tmpfs /tmp
	SHALE_TEST_NAMESPACE=$(readlink /proc/self/ns/mnt) # own_processes() of session.py asks for it
	export SHALE_TEST_NAMESPACE
	exec setpriv --ambient-caps=-all "$@"' isolate "$@"
