#!/usr/bin/env python3
"""Overview activation and dismissal end in the right client and subspace (shale-2cc.2).

Two headless outputs side by side. Monitor 1 has subspaces a b c (c empty), monitor 2 has d;
window A is on a, B on b, C on d. Each case drives real keys or the pointer and checks
the final focused window, the focused monitor and the subspace each monitor shows, not only that
IPC returned success.
"""
import json
import os
import subprocess
import sys
import tempfile
import time
import signal
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import headless_env, start_shale, write_config  # noqa: E402

SHALEC = os.environ['SHALEC_BIN']
CLIENT = os.environ['HEADLESS_CLIENT_BIN']
DRIVER = os.environ['INPUT_DRIVER_BIN']
# evdev codes for the virtual keyboard
KEYS = {'Tab': 15, 'Return': 28, 'Escape': 1, 'Super_L': 125, 'l': 38}
# Monitor size of a headless output (src/main.c) and the overview open/close animation (~200 ms).
WIDTH, HEIGHT = 1280, 720
CLOSE_WAIT = 0.4

failures = []


def check(cond, message):
    if not cond:
        failures.append(message)
        print('FAIL:', message, file=sys.stderr)


def shalec(*args, ok=True):
    p = subprocess.run([SHALEC, *args], env=env, capture_output=True, text=True, timeout=10)
    if ok and p.returncode != 0:
        raise AssertionError(f'shalec {args} failed: {p.stdout}{p.stderr}')
    return p


def windows():
    return {w['app_id']: w for w in json.loads(shalec('query', '--windows').stdout)}


def monitors():
    return json.loads(shalec('query', '-M', '--json').stdout)


def focused_monitor():
    return shalec('query', '-M', '-m', 'focused').stdout.strip()


def shown(monitor):
    """The subspace a monitor shows. No query names it: the focused subspace for the focused
    monitor, else the subspace of its visible windows (None when it shows an empty one)."""
    if monitor == focused_monitor():
        return shalec('query', '--subspaces', '-w', 'focused').stdout.strip()
    return next((w['subspace']['name'] for w in windows().values()
                 if w['visible'] and w['monitor']['name'] == monitor), None)


def focused_app():
    return next((a for a, w in windows().items() if w['focused']), None)


def wait_for(predicate, what, timeout=5):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        if predicate():
            return True
        time.sleep(0.05)
    check(False, f'timed out waiting for {what}: {windows()}')
    return False


def spawn(app_id):
    proc = subprocess.Popen([CLIENT], env=env | {'SHALE_HEADLESS_APP_ID': app_id},
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    clients[app_id] = proc
    wait_for(lambda: app_id in windows(), f'{app_id} to map')


def send(line):
    driver.stdin.write(line + '\n')
    driver.stdin.flush()
    assert driver.stdout.readline().strip() == 'done ' + line


def key(name, state):
    send(f'key {KEYS[name]} {state}')


def press(name):
    key(name, 1)
    key(name, 0)
    time.sleep(0.05)


def click(x, y):
    extent = sum(m['rectangle']['width'] for m in monitors())
    send(f'move {x} {y} {extent} {HEIGHT}')
    time.sleep(0.05)
    send('button 1')
    send('button 0')


def focus(app):
    shalec('node', windows()[app]['id'], '-f')
    wait_for(lambda: focused_app() == app, f'{app} to take focus')


def open_overview(*args):
    """Open and wait out the opening transition: until then cards grow from their windows and a
    click lands on whatever window was under the pointer."""
    shalec('overview', 'open', *args)
    time.sleep(CLOSE_WAIT)


def settle():
    """Let a close finish: an open during the close reverses it instead of starting fresh."""
    time.sleep(CLOSE_WAIT)


def expect(app, monitor, subspaces, what):
    wait_for(lambda: focused_app() == app, f'{what}: {app} focused')
    check(windows()[app]['visible'], f'{what}: {app} must be visible')
    check(focused_monitor() == monitor, f'{what}: focused monitor {focused_monitor()} != {monitor}')
    for mon, desk in subspaces.items():
        check(shown(mon) == desk, f'{what}: {mon} shows {shown(mon)}, not {desk}')
    settle()


runtime = tempfile.mkdtemp(prefix='shale-overview-activation-')
env = headless_env(runtime)
write_config(env, 'for n in ("abc"):gmatch(".") do workspace(n, {"HEADLESS-1"}) end workspace("d", {"HEADLESS-2", "any"})')
server = start_shale(env, os.path.join(runtime, 'shale.log'))
clients = {}
driver = None
try:
    # A runtime output (SIGUSR2), so SIGHUP can unplug it later.
    os.kill(server.pid, signal.SIGUSR2)
    wait_for(lambda: len(monitors()) == 2, 'monitor 2 to plug in')
    m1, m2 = (m['name'] for m in monitors())
    shalec('subspace', '-f', 'a')
    spawn('A')
    shalec('subspace', '-f', 'b')
    spawn('B')
    shalec('subspace', '-f', 'd')
    spawn('C')
    driver = subprocess.Popen([DRIVER], env=env, text=True,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    assert driver.stdout.readline().strip() == 'ready'

    # Expose, Enter: the card after the focused one (A, B, C order) on a hidden subspace.
    focus('A')
    open_overview('--mode', 'expose')
    press('Tab')
    press('Return')
    expect('B', m1, {m1: 'b', m2: 'd'}, 'expose Tab+Return')

    # Escape and a click beside the cards leave: the focus and every shown subspace are as before.
    for leave, *args in ((press, 'Escape'), (click, 5, 5)):
        open_overview('--mode', 'expose')
        press('Tab')
        leave(*args)
        settle()
        check(shalec('overview', 'search', '', ok=False).returncode != 0, f'{args}: the overview is still open')
        expect('B', m1, {m1: 'b', m2: 'd'}, f'expose, then {args}')

    # Enter from an empty subspace activates the selected card on another subspace.
    shalec('subspace', '-f', 'c')
    wait_for(lambda: focused_app() is None, 'empty subspace c to drop focus')
    open_overview('--mode', 'expose')
    press('Return')
    expect('A', m1, {m1: 'a', m2: 'd'}, 'expose Return from empty subspace')

    # Click: with current-workspace C is the only card on monitor 2, centred there.
    open_overview('--mode', 'expose', '--filter', 'current-workspace')
    click(WIDTH + WIDTH // 2, HEIGHT // 2)
    expect('C', m2, {m1: 'a', m2: 'd'}, 'expose click')

    # Switch: open selects the next card, a repeat cycles, releasing the modifier commits.
    focus('A')
    key('Super_L', 1)
    open_overview('--mode', 'switch')
    open_overview('--mode', 'switch')
    key('Super_L', 0)
    expect('C', m2, {m1: 'a', m2: 'd'}, 'switch modifier release')
    open_overview('--mode', 'switch')
    press('Escape')
    settle()
    expect('C', m2, {m1: 'a', m2: 'd'}, 'switch Escape')

    # A destroyed selected target: the selection falls back to a live card (the first, A).
    shalec('subspace', '-f', 'd')
    focus('C')
    open_overview('--mode', 'expose')
    clients.pop('C').kill()
    wait_for(lambda: 'C' not in windows(), 'C to unmap')
    time.sleep(0.1)
    press('Return')
    expect('A', m1, {m1: 'a', m2: None}, 'expose Return after the selected target died')
    spawn('C')

    # Hotplug: unplug monitor 2 with the overview open, then open and activate again.
    open_overview('--mode', 'expose')
    press('Tab')
    os.kill(server.pid, signal.SIGHUP)
    wait_for(lambda: len(monitors()) == 1, 'monitor 2 to unplug')
    press('Escape')
    check(server.poll() is None, 'shale died after unplug with the overview open')
    check(focused_monitor() == m1, f'unplug left focus on {focused_monitor()}')
    settle()
    open_overview('--mode', 'expose')
    press('Tab')
    press('Return')
    # C has the focus before the Return, so wait for B, with both facts from one answer.
    wait_for(lambda: (b := windows()['B'])['focused'] and b['visible'], 'Tab+Return after unplug to show B')
    settle()

    # Plug a monitor in with the overview open: Enter still activates a live, visible window.
    focus('A')
    open_overview('--mode', 'expose')
    os.kill(server.pid, signal.SIGUSR2)
    wait_for(lambda: len(monitors()) == 2, 'a monitor to plug in')
    press('Tab')
    press('Return')
    settle()
    check(server.poll() is None, 'shale died after plug with the overview open')
    app = focused_app()
    check(app is not None and windows()[app]['visible'],
          f'Enter after plug must focus a visible window, got {app}')
finally:
    for proc in [*clients.values(), *([driver] if driver else [])]:
        proc.kill()
    server.terminate()
    try:
        server.wait(timeout=5)
    except subprocess.TimeoutExpired:
        server.kill()

if failures:
    print(open(os.path.join(runtime, 'shale.log')).read()[-3000:], file=sys.stderr)
    sys.exit(1)
print('overview_activation: all checks passed')
