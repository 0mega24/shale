#!/usr/bin/env python3
"""contrib/reference-config.lua loads cleanly and changes nothing.

Boots shale with the generated reference config as init.lua and checks that
every key reads back equal to its compiled default, so the full example
config is proven loadable rather than assumed.
"""
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import headless_env, start_shale, write_config  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SHALEC = os.environ['SHALEC_BIN']

model = json.loads(subprocess.run(
    [sys.executable, str(ROOT / 'scripts/gen-reference.py'), '--json', '/dev/stdout'],
    check=True, capture_output=True, text=True).stdout)

runtime = Path(tempfile.mkdtemp(prefix='shale-reference-config-'))
env = headless_env(runtime)
# The sentinel proves the file was evaluated rather than silently skipped.
write_config(env, (ROOT / 'contrib/reference-config.lua').read_text() +
             'config("scratchpad.profile_reference_sentinel", "loaded")\n')
log_path = runtime / 'shale.log'
server = start_shale(env, log_path)
failures = []


def same(actual, expected):
    if actual == expected:
        return True
    try:
        return float(actual) == float(expected)
    except ValueError:
        return False


try:
    lua_errors = [line for line in log_path.read_text().splitlines()
                  if 'lua' in line.lower() and ('error' in line.lower() or 'fail' in line.lower())]
    if lua_errors:
        failures.append(f'Lua reported errors: {lua_errors[:3]}')
    sentinel = subprocess.run([SHALEC, 'config', 'scratchpad.profile_reference_sentinel'], env=env,
                              capture_output=True, text=True, timeout=5).stdout.strip()
    if sentinel != 'loaded':
        failures.append(f'init.lua was not evaluated (sentinel={sentinel!r})')
    for entry in model['config']:
        if entry['default'] is None:
            continue
        out = subprocess.run([SHALEC, 'config', entry['key']], env=env,
                             capture_output=True, text=True, timeout=5)
        value = out.stdout.rstrip('\n')
        if out.returncode != 0 or not same(value, entry['default']):
            failures.append(f"{entry['key']}: expected {entry['default']!r}, got {value!r} {out.stderr.strip()}")
finally:
    server.terminate()
    try:
        server.wait(timeout=5)
    except subprocess.TimeoutExpired:
        server.kill()

for failure in failures:
    print('FAIL:', failure, file=sys.stderr)
if failures:
    sys.exit(1)
print(f"reference_config: {len(model['config'])} keys load at their defaults")
