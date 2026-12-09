#!/usr/bin/env python3
"""Seeded random hotplug, group, desktop and window stress run (shale-84p).

Starts a headless shale with SHALE_CHECK_MODEL=1 and 2-3 outputs, then does
HOTPLUG_STEPS (default 500) random actions. SHALE_CHECK_MODEL aborts shale at
the first IPC command that breaks the window model, and the sanitizer build
aborts at the first memory error, so a dead shale is the failure signal.
HOTPLUG_SEED replays a run; a failure prints the replay command.
"""
import json
import os
import random
import signal
import subprocess
import sys
import tempfile
from pathlib import Path
from desktop_session import headless_env, start_shale, wait_until

SHALEC = os.environ['SHALEC_BIN']
CLIENT = os.environ['HEADLESS_CLIENT_BIN']
SEED = int(os.environ.get('HOTPLUG_SEED') or random.randrange(1 << 32))
STEPS = int(os.environ.get('HOTPLUG_STEPS', '500'))
MAX_OUTPUTS = 4
MAX_CLIENTS = 6


def shalec(*args):
    """Runs shalec; a rejected command is fine, the check is that shale lives."""
    return subprocess.run([SHALEC, *args], env=env, capture_output=True, text=True, timeout=10)


def query(*args):
    p = shalec('query', *args)
    assert p.returncode == 0, f'query {args}: {p.stderr}'
    return p.stdout


def monitor_count():
    """Live monitors: a parked role keeps its monitor listed, with no output."""
    return sum(m['enabled'] for m in json.loads(query('-M', '--json')))


def hotplug(sig, delta):
    """SIGUSR2 adds a headless output, SIGHUP drops the newest runtime one (src/main.c)."""
    want = monitor_count() + delta
    server.send_signal(sig)
    wait_until(lambda: monitor_count() == want, 5, f'{want} monitors')


def add_output():
    global added
    if monitor_count() < MAX_OUTPUTS:
        hotplug(signal.SIGUSR2, 1)
        added += 1


def remove_output():
    global added
    if added:
        hotplug(signal.SIGHUP, -1)
        added -= 1


def open_client():
    if len(clients) < MAX_CLIENTS:
        c = subprocess.Popen([CLIENT], env=env, stdout=subprocess.PIPE, text=True)
        clients.append(c)
        assert 'mapped' in c.stdout.readline(), 'client never mapped'


def close_client():
    if clients:
        c = clients.pop(rng.randrange(len(clients)))
        c.kill()
        c.wait()


def windows():
    return [w['id'] for w in json.loads(query('--windows'))]


def move_window():
    ids = windows()
    if ids:
        if rng.random() < 0.5:
            shalec('node', rng.choice(ids), '-d', rng.choice(query('-D').split()))
        else:
            shalec('node', rng.choice(ids), '-m', rng.choice(query('-M').split()))


def move_desktop():
    shalec('desktop', rng.choice(query('-D').split()), '-m', rng.choice(query('-M').split()))


def switch_group():
    """Groups bind roles to the first two outputs' identities, with a random disconnect policy."""
    monitors = json.loads(query('-M', '--json'))
    for role, m in zip(('a', 'b'), monitors[:2]):
        i = m['identity']
        shalec('group', '-r', role, f"{i['make']}:{i['model']}:{i['serial']}")
        shalec('group', '--policy', role, rng.choice(('park', 'collapse')))
    desktops = query('-D').split()
    shalec('group', '-g', 'g', f'a:{rng.choice(desktops)}', f'b:{rng.choice(desktops)}')
    shalec('group', '-a', 'g')


ACTIONS = [add_output, remove_output, move_desktop, switch_group, open_client, close_client,
           move_window]

rng = random.Random(SEED)
print(f'HOTPLUG_SEED={SEED} steps={STEPS}', flush=True)
runtime = tempfile.TemporaryDirectory(prefix='shale-stress-')
log = Path(runtime.name, 'shale.log')
env = headless_env(runtime.name, SHALE_CHECK_MODEL='1')
server = start_shale(env, log)
clients = []
added = 0
where = 'setup'
try:
    for _ in range(rng.randint(1, 2)):
        add_output()
    for step in range(STEPS):
        action = rng.choice(ACTIONS)
        where = f'step {step} ({action.__name__})'
        print(where, flush=True)
        action()
        assert server.poll() is None, f'shale exited with status {server.returncode}'
        query('-T')  # an IPC command, so SHALE_CHECK_MODEL checks the model after the action
    where = 'shutdown (wm -q)'
    shalec('wm', '-q')
    assert server.wait(timeout=10) == 0, f'shale exit status {server.returncode}'
except BaseException as e:
    print(f'FAIL at {where}: {e!r}', file=sys.stderr)
    print('--- last 60 lines of the shale log', file=sys.stderr)
    print(''.join(log.read_text(errors='replace').splitlines(True)[-60:]), file=sys.stderr)
    build = Path(os.environ['SHALE_BIN']).resolve().parents[1]
    print(f'HOTPLUG_SEED={SEED} HOTPLUG_STEPS={STEPS} meson test -C {build} hotplug_stress',
          file=sys.stderr)
    sys.exit(1)
finally:
    for c in clients:
        c.kill()
        c.wait()
    if server.poll() is None:
        server.kill()
        server.wait()
    runtime.cleanup()
print(f'hotplug_stress: {STEPS} steps passed')
