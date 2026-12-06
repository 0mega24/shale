#!/usr/bin/env python3
"""Reject test skips in a Meson JSON log, except the allow-listed reasons."""

import json
import sys

DRM_REASON = 'SKIP: no usable DRM render node'

# Test name -> the one SKIP line that is allowed for it. Runners have no DRM device, so
# wayland_legacy-drm cannot run there. A missing tool (Pillow, grim, slurp, xdotool) is an
# environment fault: it is not allowed and fails the gate.
ALLOWED = {
    'wayland_legacy-drm': DRM_REASON,
}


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
            output = test.get('stdout') or ''
            skips = [s for s in output.splitlines() if s.startswith('SKIP:')]
            if name in ALLOWED and skips == [ALLOWED[name]]:
                print(f'Allowed skip: {name}: {ALLOWED[name]}')
            else:
                rejected.append(name)
                print(f'Unexpected skip: {name}: {output.strip()}', file=sys.stderr)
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
