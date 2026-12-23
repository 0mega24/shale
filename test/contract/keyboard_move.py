#!/usr/bin/env python3
"""Keyboard window movement follows pointer-drag semantics.

Two headless outputs side by side (HEADLESS-1 west, HEADLESS-2 east). `node -v
DIR` must drop a tiled window on the neighbour's facing edge, swap when that
order already holds, cross to the adjacent monitor at the edge, and nudge
floating windows by `move_step`; `node -D SEL ZONE` is the exact drop a drag
performs.
"""
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import capture, headless_env, pixel, start_shale  # noqa: E402

SHALEC = os.environ['SHALEC_BIN']
CLIENT = os.environ['HEADLESS_CLIENT_BIN']
DRIVER = os.environ['INPUT_DRIVER_BIN']
# evdev codes for the virtual keyboard
KEYS = {'h': 35, 'j': 36, 'k': 37, 'l': 38, 'space': 57, 'Escape': 1, 'BackSpace': 14}

failures = []


def check(cond, message):
    if not cond:
        failures.append(message)
        print('FAIL:', message, file=sys.stderr)


def shalec(*args, ok=True):
    p = subprocess.run([SHALEC, *args], env=env, capture_output=True,
                       text=True, timeout=10)
    if ok and p.returncode != 0:
        raise AssertionError(f'shalec {args} failed: {p.stdout}{p.stderr}')
    return p


def windows():
    return {w['app_id']: w for w in json.loads(shalec('query', '--windows').stdout)}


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
    clients.append(proc)
    wait_for(lambda: app_id in windows(), f'{app_id} to map')


def send(*lines):
    for line in lines:
        driver.stdin.write(line + '\n')
        driver.stdin.flush()
        assert driver.stdout.readline().strip() == 'done ' + line
    time.sleep(0.05)


def press(name):
    send(f'key {KEYS[name]} 1', f'key {KEYS[name]} 0')


def pointer_to(app, dx=0):
    r = rect(app)
    send(f"move {r['x'] + r['width'] // 2 + dx} {r['y'] + r['height'] // 2} 2560 720")


def drag():
    pointer_to('B')
    send('modifiers 64', 'button 1')
    pointer_to('A', 40)
    pointer_to('A')


# How a move starts, and how it ends in a centre drop on A.
CENTRE_DROPS = {
    'chord': (lambda: shalec('node', windows()['B']['id'], '--chord', toward_name('B', 'A')), lambda: press('space')),
    'drag': (drag, lambda: send('button 0', 'modifiers 0')),
}


def toward_name(src, dst):
    return {'h': 'west', 'j': 'south', 'k': 'north', 'l': 'east'}[toward(src, dst)]


def toward(src, dst):
    """The h/j/k/l key pointing from window src toward window dst."""
    a, b = rect(src), rect(dst)
    dx = (b['x'] + b['width'] / 2) - (a['x'] + a['width'] / 2)
    dy = (b['y'] + b['height'] / 2) - (a['y'] + a['height'] / 2)
    if abs(dx) >= abs(dy):
        return 'l' if dx > 0 else 'h'
    return 'j' if dy > 0 else 'k'


def rect(app):
    return windows()[app]['rectangle']


def monitor(app):
    return windows()[app]['monitor']['name']


LETTERS = {'h': 'X.... X.... X.XX. XX..X X...X X...X X...X', 'space': '..... ..... ..... ..... X...X X...X XXXXX'}


def badge(app):
    """The cells that are lit in the badge in the middle of a window, or None without its dark ground."""
    frame, r = capture(env), rect(app)
    left, top = r['x'] + r['width'] // 2 - 5, r['y'] + r['height'] // 2 - 7
    if max(pixel(frame, left - 5, top - 4)) > 20:
        return None
    return ' '.join(''.join('X' if min(pixel(frame, left + 2 * x, top + 2 * y)) > 250 else '.' for x in range(5))
                    for y in range(7))


runtime = tempfile.mkdtemp(prefix='shale-keyboard-move-')
env = headless_env(runtime, SHALE_HEADLESS_EXTRA_OUTPUTS='1', SHALE_HEADLESS_POINTER='click')
server = start_shale(env, os.path.join(runtime, 'shale.log'))
clients = []
try:
    driver = subprocess.Popen([DRIVER], env=env, text=True,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    clients.append(driver)
    assert driver.stdout.readline().strip() == 'ready'

    spawn('A')
    spawn('B')
    west_monitor = monitor('A')
    check(rect('A')['x'] < rect('B')['x'], 'expected A|B after mapping')

    # B west onto A's facing (east) edge: that order already holds, so it
    # swaps like a centre drop.
    shalec('node', windows()['B']['id'], '-v', 'west')
    wait_for(lambda: rect('B')['x'] < rect('A')['x'], 'B to swap west of A')
    check(windows()['B']['focused'], 'moved window keeps focus')

    p = shalec('node', windows()['B']['id'], '-v', 'west', ok=False)
    check(p.returncode != 0, 'nothing west of the west monitor must be an error')

    # Back east (swap), then east again crosses onto the empty east monitor,
    # the same result as dropping on an empty subspace with the pointer.
    shalec('node', windows()['B']['id'], '-v', 'east')
    wait_for(lambda: rect('B')['x'] > rect('A')['x'], 'B to swap back east')
    shalec('node', windows()['B']['id'], '-v', 'east')
    wait_for(lambda: monitor('B') != west_monitor, 'B to cross to the east monitor')
    check(windows()['B']['focused'], 'crossing monitors keeps focus on the moved window')
    focused_monitor = shalec('query', '-M', '-m', 'focused').stdout.strip()
    check(focused_monitor == monitor('B'),
          f'focused monitor should follow the moved window, got {focused_monitor!r}')

    # Directional monitor selectors resolve geometrically.
    shalec('monitor', '-f', 'west')
    check(shalec('query', '-M', '-m', 'focused').stdout.strip() == west_monitor,
          'monitor -f west should focus the west monitor')

    # Entering from the east lands on A's east edge.
    shalec('node', windows()['B']['id'], '-v', 'west')
    wait_for(lambda: monitor('B') == west_monitor and rect('B')['x'] > rect('A')['x'],
             'B to return beside A on its east edge')

    # Explicit drop zones mirror a drag onto a window's edge.
    shalec('node', windows()['B']['id'], '-D', windows()['A']['id'], 'north')
    wait_for(lambda: rect('B')['y'] < rect('A')['y'] and rect('B')['x'] == rect('A')['x'],
             'B dropped on A north edge to stack above it')
    shalec('node', windows()['B']['id'], '-D', windows()['A']['id'])
    wait_for(lambda: rect('B')['y'] > rect('A')['y'], 'centre drop to swap B and A')
    p = shalec('node', windows()['B']['id'], '-D', windows()['A']['id'], 'diagonal', ok=False)
    check(p.returncode != 0, 'invalid drop zone must be rejected')

    # Floating windows move by move_step, like a short pointer move.
    shalec('config', 'move_step', '37')
    shalec('node', windows()['A']['id'], '-t', 'floating')
    wait_for(lambda: windows()['A']['state'] == 'floating', 'A to float')
    before = rect('A')
    shalec('node', windows()['A']['id'], '-v', 'east')
    after = rect('A')
    check(after['x'] - before['x'] == 37 and after['y'] == before['y'],
          f'floating -v east should move 37px, {before} -> {after}')

    # Chorded keyboard drops: first key picks the target the way pointer
    # travel would, the second picks its zone, exactly like a drop.
    shalec('node', windows()['A']['id'], '-t', 'tiled')
    wait_for(lambda: windows()['A']['state'] == 'tiled', 'A to tile again')

    # Escape leaves the layout untouched.
    layout = (rect('A'), rect('B'))
    shalec('node', windows()['B']['id'], '--chord')
    press(toward('B', 'A'))
    press('Escape')
    press('h')  # outside the mode again: an ordinary key, no move
    check((rect('A'), rect('B')) == layout, 'Escape must cancel the chord')

    # Start from A|B so the west-edge drop has to change something.
    shalec('node', windows()['A']['id'], '-D', windows()['B']['id'], 'west')
    wait_for(lambda: rect('A')['x'] < rect('B')['x'] and rect('A')['y'] == rect('B')['y'],
             'A|B before chords')

    # target A, then its west edge: B lands left of A, side by side. The badge on A names the next key.
    check(badge('A') is None, 'a badge before the chord')
    shalec('node', windows()['B']['id'], '--chord')
    wait_for(lambda: badge('A') == LETTERS['h'], 'the h on A')
    press(toward('B', 'A'))
    wait_for(lambda: badge('A') == LETTERS['space'], 'the space symbol on A')
    press('h')
    check(badge('A') is None, 'a badge after the drop')
    wait_for(lambda: rect('B')['x'] < rect('A')['x'] and rect('B')['y'] == rect('A')['y'],
             'chord target+west to put B left of A')
    check(windows()['B']['focused'], 'the chorded window keeps focus')

    # target A, then its south edge: B stacks below A.
    shalec('node', windows()['B']['id'], '--chord')
    press(toward('B', 'A'))
    press('j')
    wait_for(lambda: rect('B')['y'] > rect('A')['y'] and rect('B')['x'] == rect('A')['x'],
             'chord target+south to stack B under A')

    # --chord DIR preselects the target; Space swaps like a centre drop.
    before_a, before_b = rect('A'), rect('B')
    shalec('node', windows()['B']['id'], '--chord', 'north')
    press('space')
    wait_for(lambda: rect('B') == before_a and rect('A') == before_b,
             'chord north+space to swap B with A')

    # BackSpace returns to target selection without moving anything.
    layout = (rect('A'), rect('B'))
    shalec('node', windows()['B']['id'], '--chord')
    press(toward('B', 'A'))
    press('BackSpace')
    press('Escape')
    check((rect('A'), rect('B')) == layout, 'BackSpace then Escape must not move')

    p = shalec('node', windows()['B']['id'], '--chord', 'west', ok=False)
    check(p.returncode != 0, '--chord toward nothing must be rejected')

    # A window that leaves the tree during its move is not dropped on another one.
    for way, (start, drop) in CENTRE_DROPS.items():
        for state in ('fullscreen', 'floating'):
            layout = (rect('A'), rect('B'))
            start()
            shalec('node', windows()['B']['id'], '-t', state)
            drop()
            states = (windows()['A']['state'], windows()['B']['state'])
            check(states == ('tiled', state), f'{way}, {state} before the drop: {states}')
            shalec('node', windows()['B']['id'], '-t', 'tiled')
            check((rect('A'), rect('B')) == layout, f'{way}, {state} before the drop: the layout changed')

    # A monitor with no tiled window is an empty target, also with a window that is not tiled.
    shalec('monitor', '-f', 'east')
    spawn('C')
    for state in ('fullscreen', 'floating'):
        shalec('node', windows()['C']['id'], '-t', state)
        for way in ('-v', '--chord'):
            p = shalec('node', windows()['B']['id'], way, 'east', ok=False)
            if way == '--chord':
                press('space')
            check(p.returncode == 0 and monitor('B') != west_monitor, f'{way} east to a monitor with a {state} window')
            shalec('node', windows()['B']['id'], '-w', shalec('query', '--subspaces', '-m', west_monitor).stdout.split()[0])
finally:
    for proc in clients:
        proc.kill()
    server.terminate()
    try:
        server.wait(timeout=5)
    except subprocess.TimeoutExpired:
        server.kill()

if failures:
    print(open(os.path.join(runtime, 'shale.log')).read()[-3000:], file=sys.stderr)
    sys.exit(1)
print('keyboard_move: all checks passed')
