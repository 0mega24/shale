#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Reject each test skip in a Meson JSON log: a missing tool or device is a fault of the runner."""

import json
import sys


def main(path):
    count = 0
    rejected = []
    with open(path, encoding='utf-8') as log:
        for line in log:
            test = json.loads(line)
            count += 1
            if test['result'] != 'SKIP':
                continue
            name = test['name'].split(':')[-1]
            rejected.append(name)
            print(f'Unexpected skip: {name}: {(test.get("stdout") or "").strip()}', file=sys.stderr)
    if not count:
        raise ValueError('test log is empty')
    if rejected:
        return 1
    print(f'Skip gate passed ({count} test results)')
    return 0


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(f'usage: {sys.argv[0]} TESTLOG.json')
    try:
        sys.exit(main(sys.argv[1]))
    except (OSError, ValueError, KeyError, TypeError) as error:
        sys.exit(f'skip gate: {error}')
