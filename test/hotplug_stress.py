#!/usr/bin/env python3
"""Seeded random hotplug, group, desktop and window stress run (shale-84p).

Starts a headless shale with SHALE_CHECK_MODEL=1 and 2-3 outputs, then does
HOTPLUG_STEPS (default 500) random actions. SHALE_CHECK_MODEL aborts shale at
the first IPC command that breaks the window model, and the sanitizer build
aborts at the first memory error, so a dead shale is the failure signal.
HOTPLUG_SEED replays a run; a failure prints the replay command.

A round trip unplugs outputs, plugs them in again and compares each window, each desktop, each
monitor and the focus with the picture before. A window that is gone always fails. EXPECTED names
what the old model loses: these losses are counted and printed (shale-ifba.5).
"""
import collections
import json
import os
import random
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from desktop_session import headless_env, start_shale, wait_until

SHALEC = os.environ['SHALEC_BIN']
CLIENT = os.environ['HEADLESS_CLIENT_BIN']
SEED = int(os.environ.get('HOTPLUG_SEED') or random.randrange(1 << 32))
STEPS = int(os.environ.get('HOTPLUG_STEPS', '500'))
MAX_OUTPUTS = 4
MAX_CLIENTS = 6
# Stage 6 makes this set empty: then each loss fails.
EXPECTED = {'focus', 'place', 'shown', 'size', 'position'}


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


def picture():
    seen = {}
    for w in json.loads(query('--windows')):
        r = w['rectangle']
        seen['window ' + w['id']] = {
            'place': (w['monitor']['name'], w['desktop']['id']), 'size': (r['width'], r['height']),
            'position': (r['x'], r['y']), 'state': w['state'], 'shown': w['visible'],
            'focus': w['focused']}
    for m in json.loads(query('-M', '--json')):
        seen['monitor ' + m['name']] = {
            'enabled': m['enabled'], 'box': m['rectangle'],
            'desktops': query('-D', '-m', m['name']).split()}
    seen['focused monitor'] = {'focus': query('-M', '-m', 'focused').strip()}
    return seen


def settled():
    """The picture after 0.4 s without a change: a window that fades out still counts as visible."""
    last, since = picture(), time.monotonic()
    end = since + 5
    while time.monotonic() - since < 0.4:
        assert time.monotonic() < end, 'the picture does not settle'
        time.sleep(0.05)
        now = picture()
        if now != last:
            last, since = now, time.monotonic()
    return last


def round_trip():
    global trips
    if not added:
        return
    before = settled()
    count = rng.randint(1, added)
    for _ in range(count):
        hotplug(signal.SIGHUP, -1)
    away = picture()
    for _ in range(count):
        hotplug(signal.SIGUSR2, 1)
    after = settled()
    trips += 1
    for name, old in before.items():
        assert name in after and (name in away or not name.startswith('window')), f'{name} is gone'
        for key, value in old.items():
            if after[name][key] != value:
                losses[key] += 1
                print(f'LOST {name} {key}: {value} -> {after[name][key]}', flush=True)
                assert key in EXPECTED, f'{name} lost its {key}'


def change_state():
    if ids := windows():
        shalec('node', rng.choice(ids), '-t', rng.choice(('floating', 'fullscreen', 'tiled')))


def focus_any():
    """A window or a desktop, also one on a parked monitor: shale refuses that (shale-abk6.7)."""
    if (ids := windows()) and rng.random() < 0.5:
        shalec('node', rng.choice(ids), '-f')
    else:
        shalec('desktop', '-f', rng.choice(query('-D').split()))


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
           move_window, change_state, focus_any, round_trip]

rng = random.Random(SEED)
print(f'HOTPLUG_SEED={SEED} steps={STEPS}', flush=True)
runtime = tempfile.TemporaryDirectory(prefix='shale-stress-')
log = Path(runtime.name, 'shale.log')
env = headless_env(runtime.name, SHALE_CHECK_MODEL='1')
server = start_shale(env, log)
clients = []
added = trips = 0
losses = collections.Counter()
where = 'setup'
try:
    for _ in range(rng.randint(1, 2)):
        add_output()
    where = 'the first round trip'
    shalec('monitor', '-f', query('-M').split()[-1])
    open_client()
    round_trip()  # the old model leaves the focus on the other screen
    assert losses or not EXPECTED, 'the focus came back: make EXPECTED empty'
    for step in range(STEPS):
        action = rng.choice(ACTIONS)
        where = f'step {step} ({action.__name__})'
        print(where, flush=True)
        action()
        assert server.poll() is None, f'shale exited with status {server.returncode}'
        query('-T')  # an IPC command, so SHALE_CHECK_MODEL checks the model after the action
        live = {m['name'] for m in json.loads(query('-M', '--json')) if m['enabled']}
        for w in json.loads(query('--windows')):
            assert not w['focused'] or w['monitor']['name'] in live, f'no screen, but focus: {w}'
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
print(f'hotplug_stress: {STEPS} steps passed, {trips} round trips, expected losses {dict(losses)}')
