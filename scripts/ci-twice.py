#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Runs a make target for the revert gate. What is red runs once more, alone: a test by its name, else the whole target.
usage: ci-twice.py BASE TARGET [VAR=value…]
It says to the job (GITHUB_OUTPUT), each as a JSON list: `red`, what was red twice; `flaky`, what was green the second time; `unpicked`,
the red contracts that the merge gate did not run for BASE to HEAD. A job that ends without `red` was not broken by a test."""
import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path

# The machine or the network is at fault, not the commit.
NOT_OURS = re.compile(r'No space left on device|Cannot allocate memory|Could not resolve host|unable to download|Connection (?:refused|timed out)|'
                      r'cannot connect to|error: unexpected end-of-file|Network is unreachable')
BAD = {'FAIL', 'TIMEOUT', 'ERROR', 'UNEXPECTEDPASS', 'INTERRUPT'}


def run(command):
    """(status, the end of what it says), and it says it at once."""
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace')
    lines = []
    for line in process.stdout:
        print(line, end='', flush=True)
        lines = [*lines[-400:], line]
    return process.wait(), ''.join(lines)


def red_tests(since):
    """The tests that were red after this time, in the logs of all build folders."""
    red = set()
    for log in Path().glob('build*/meson-logs/testlog*.json'):
        if log.stat().st_mtime >= since:
            red |= {test['name'].split(':')[-1].strip() for test in map(json.loads, log.read_text().splitlines()) if test['result'] in BAD}
    return sorted(red)


def unpicked(base, red):
    build = next((path.parent.parent for path in Path().glob('build*/meson-info/intro-tests.json') if 'asan' not in str(path) and 'release' not in str(path)), None)
    if not red or not build:
        return []
    done = subprocess.run([sys.executable, 'scripts/pick-tests.py', str(build), base, '--not', *red], capture_output=True, text=True)
    return done.stdout.split()


def tell(**lists):
    with open(os.environ.get('GITHUB_OUTPUT', '/dev/stdout'), 'a') as out:
        for name, words in lists.items():
            print(f'{name}={json.dumps(words)}', file=out)


def main(base, target, *variables):
    start = time.time()
    status, _ = run(['make', target, *variables])
    if status == 0:
        tell(red=[], flaky=[], unpicked=[])
        return 0
    first = red_tests(start)
    print(f'\n=== red: {" ".join(first) or target}. Once more, alone.\n', flush=True)
    start = time.time()
    alone = [f'TESTS=--num-processes 1 {" ".join(first)}'] if first else []
    status, said = run(['make', target, *variables, *alone])
    second = [test for test in red_tests(start) if test in first] if first else []
    if status != 0 and not second:
        if NOT_OURS.search(said):
            print(f'=== the runner broke, not {target}: {NOT_OURS.search(said)[0]}')
            return 1  # without `red`
        second = [target]
    tell(red=second, flaky=[] if second == [target] else [test for test in first or [target] if test not in second], unpicked=unpicked(base, [test for test in second if test in first]))
    return bool(second)


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
