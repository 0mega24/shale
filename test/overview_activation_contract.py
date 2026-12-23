#!/usr/bin/env python3
"""Overview activation and dismissal end in the right client and desktop (shale-2cc.2).

Two headless outputs side by side. Monitor 1 has desktops a b c (c empty), monitor 2 has d e
(e empty); window A is on a, B on b, C on d. Each case drives real keys or the pointer and checks
the final focused window, the focused monitor and the desktop each monitor shows, not only that
IPC returned success.
"""
import json
import os
import subprocess
import sys
import tempfile
import time
import signal
from desktop_session import headless_env, start_shale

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
    """The desktop a monitor shows. No query names it: the focused desktop for the focused
    monitor, else the desktop of its visible windows (None when it shows an empty one)."""
    if monitor == focused_monitor():
        return shalec('query', '-D', '-d', 'focused').stdout.strip()
    return next((w['desktop']['name'] for w in windows().values()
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


def strip_center(monitor_x, count, index, ratio):
    """Centre of a strip box: the formula of position_workspace_strip with default gaps."""
    gap = 20
    available_w = WIDTH - gap * (count + 1)
    available_h = round(HEIGHT * ratio) - gap * 2
    scale = min(available_w / (count * WIDTH), available_h / HEIGHT)
    width, height = round(WIDTH * scale), round(HEIGHT * scale)
    x = monitor_x + (WIDTH - (width * count + gap * (count - 1))) // 2 + index * (width + gap)
    return x + width // 2, gap + height // 2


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


def expect(app, monitor, desktops, what):
    wait_for(lambda: focused_app() == app, f'{what}: {app} focused')
    check(windows()[app]['visible'], f'{what}: {app} must be visible')
    check(focused_monitor() == monitor, f'{what}: focused monitor {focused_monitor()} != {monitor}')
    for mon, desk in desktops.items():
        check(shown(mon) == desk, f'{what}: {mon} shows {shown(mon)}, not {desk}')
    settle()


runtime = tempfile.mkdtemp(prefix='shale-overview-activation-')
env = headless_env(runtime)
server = start_shale(env, os.path.join(runtime, 'shale.log'))
clients = {}
driver = None
try:
    # A runtime output (SIGUSR2), so SIGHUP can unplug it later.
    os.kill(server.pid, signal.SIGUSR2)
    wait_for(lambda: len(monitors()) == 2, 'monitor 2 to plug in')
    m1, m2 = (m['name'] for m in monitors())
    shalec('monitor', m1, '-d', 'a', 'b', 'c')
    shalec('monitor', m2, '-d', 'd', 'e')
    shalec('desktop', '-f', 'a')
    spawn('A')
    shalec('desktop', '-f', 'b')
    spawn('B')
    shalec('desktop', '-f', 'd')
    spawn('C')
    driver = subprocess.Popen([DRIVER], env=env, text=True,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    assert driver.stdout.readline().strip() == 'ready'

    # Expose, Enter: the card after the focused one (A, B, C order) on a hidden desktop.
    focus('A')
    open_overview('--mode', 'expose')
    press('Tab')
    press('Return')
    expect('B', m1, {m1: 'b', m2: 'd'}, 'expose Tab+Return')

    # Escape restores focus and every shown desktop after moving the selection.
    open_overview('--mode', 'expose')
    press('Tab')
    press('Escape')
    settle()
    expect('B', m1, {m1: 'b', m2: 'd'}, 'expose Escape')

    # Enter from an empty desktop activates the selected card on another desktop.
    shalec('desktop', '-f', 'c')
    wait_for(lambda: focused_app() is None, 'empty desktop c to drop focus')
    open_overview('--mode', 'expose')
    press('Return')
    expect('A', m1, {m1: 'a', m2: 'd'}, 'expose Return from empty desktop')

    # Click: with current-desktop C is the only card on monitor 2, centred there.
    open_overview('--mode', 'expose', '--filter', 'current-desktop')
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

    # Workspaces: Tab walks the global desktop order (a b c d e); Enter jumps to empty e.
    focus('A')
    open_overview('--mode', 'workspaces')
    for _ in range(4):
        press('Tab')
    press('Return')
    wait_for(lambda: focused_monitor() == m2 and shown(m2) == 'e', 'workspaces Enter to e')
    check(focused_app() is None, f'workspaces Enter on empty e left {focused_app()} focused')
    check(shown(m1) == 'a', f'workspaces Enter changed {m1} to {shown(m1)}')
    settle()

    # Workspaces Escape keeps the empty desktop and its monitor.
    open_overview('--mode', 'workspaces')
    press('Tab')
    press('Escape')
    settle()
    check(focused_monitor() == m2 and shown(m2) == 'e', 'workspaces Escape must not move')

    # Workspaces click on a miniature with a window: that window, on its desktop.
    open_overview('--mode', 'workspaces')
    click(*strip_center(0, 3, 1, 0.30))
    expect('B', m1, {m1: 'b', m2: None}, 'workspaces click on b')

    # Activities click on an empty strip item jumps to that desktop.
    open_overview('--mode', 'activities')
    click(*strip_center(0, 3, 2, 0.16))
    wait_for(lambda: focused_monitor() == m1 and shown(m1) == 'c', 'activities click on c')
    check(focused_app() is None, f'activities click on empty c left {focused_app()} focused')
    settle()

    # Activities Enter activates the selected card, here from the empty desktop c.
    open_overview('--mode', 'activities')
    press('Return')
    expect('A', m1, {m1: 'a', m2: None}, 'activities Return')

    # A destroyed selected target: the selection falls back to a live card (the first, A).
    shalec('desktop', '-f', 'd')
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
print('overview_activation_contract: all checks passed')
