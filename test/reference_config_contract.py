#!/usr/bin/env python3
"""contrib/reference-config.lua loads cleanly and changes nothing.

Boots shale with the generated reference config as init.lua and checks that
every key reads back equal to its compiled default, so the full example
config is proven loadable rather than assumed.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SHALE = os.environ['SHALE_BIN']
SHALEC = os.environ['SHALEC_BIN']

model = json.loads(subprocess.run(
    [sys.executable, str(ROOT / 'scripts/gen-reference.py'), '--json', '/dev/stdout'],
    check=True, capture_output=True, text=True).stdout)

runtime = Path(tempfile.mkdtemp(prefix='shale-reference-config-'))
config_dir = runtime / 'config/shale'
config_dir.mkdir(parents=True)
shutil.copy(ROOT / 'contrib/reference-config.lua', config_dir / 'init.lua')
# Proves the file was evaluated rather than silently skipped.
with open(config_dir / 'init.lua', 'a') as init:
    init.write('config("scratchpad.profile_reference_sentinel", "loaded")\n')
env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime),
           XDG_CONFIG_HOME=str(runtime / 'config'), WLR_BACKENDS='headless',
           WLR_RENDERER='gles2', WLR_LIBINPUT_NO_DEVICES='1')
env.pop('WAYLAND_DISPLAY', None)
env.pop('DISPLAY', None)
log_path = runtime / 'shale.log'
log = log_path.open('w')
server = subprocess.Popen([SHALE], env=env, stdout=log, stderr=log)
failures = []


def same(actual, expected):
    if actual == expected:
        return True
    try:
        return float(actual) == float(expected)
    except ValueError:
        return False


try:
    socket = runtime / 'shale-socket'
    until = time.monotonic() + 10
    while not socket.exists():
        assert server.poll() is None, log_path.read_text()[-2000:]
        assert time.monotonic() < until, 'shale never created its socket'
        time.sleep(0.05)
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
    log.close()

for failure in failures:
    print('FAIL:', failure, file=sys.stderr)
if failures:
    sys.exit(1)
print(f"reference_config_contract: {len(model['config'])} keys load at their defaults")
