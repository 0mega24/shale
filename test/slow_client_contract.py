#!/usr/bin/env python3
"""An app that does not read its events for a moment keeps its connection (shale-aanb). libwayland drops a
client whose event buffer is full, and the default of 4096 bytes is full after some seconds of pointer
motion. The buffer still has a limit: an app that never reads is dropped, so shale's memory is bounded.

A new window draws its first frame at the size of its place, wherever that is (shale-abk6.1).
A floating window that answers two resizes late keeps the last size, and its old content stays inside it.
One of the user that is larger than the monitor stays so when its client rounds the size.
One that sets its own size gets it, also when a new state (here the lost focus) is on its way to it.
"""
import json
import os
import signal
import sys
import time
from desktop_session import DesktopSession, capture, pixel

BUSY, STEP, LIMIT = 10000, 2000, 80000  # motions: 10 s of a 1000 Hz mouse; per command; over 1 MiB

RULES = '''rule("borderless", {border = false})
rule("floats", {state = "floating"})
rule("full", {state = "fullscreen"})
rule("far", {desktop = "far"})
rule("scratch", {state = "scratch"})
'''
# app: what comes before it opens. Each one opens beside the ones before.
FIRST_FRAMES = {
    'alone': [], 'beside': [], 'below': [],
    'preselected': [('node', '-p', 'west'), ('node', '-o', '0.3')],
    'overlay': [('config', 'presel_feedback_mode', 'overlay'), ('node', '-p', 'north'), ('node', '-o', '0.7')],
    'receptacle': [('node', '-i')],
    'borderless': [], 'floats': [], 'full': [], 'far': [], 'scratch': [], 'monocle': [('desktop', '-l', 'monocle')],
}

with DesktopSession('config("border_width", 0)\n' + RULES) as session:
    client, log = session.start([session.env['HEADLESS_CLIENT_BIN']], 'slow',
                                extra={'SHALE_HEADLESS_APP_ID': 'slow', 'SHALE_HEADLESS_POINTER': 'log'})

    def window(app='slow'):
        return next((w for w in json.loads(session.ipc('query', '--windows')) if w['app_id'] == app), None)

    session.wait(window)
    box = window()['rectangle']
    outputs = [m['rectangle'] for m in json.loads(session.ipc('query', '-M', '--json'))]
    x, y = box['x'] + box['width'] // 2, box['y'] + box['height'] // 2
    size = f"{max(o['x'] + o['width'] for o in outputs)} {max(o['y'] + o['height'] for o in outputs)}"

    def flood(count):
        """Returns the number of motions that filled the buffer, or None."""
        for sent in range(STEP, count + 1, STEP):
            session.input(f'flood {STEP} {x} {y} {size}', settle=0)
            if 'Data too big for buffer' in (session.path / 'compositor.log').read_text():
                return sent
        return None

    session.input(f'move {x} {y} {size}')
    session.wait(lambda: 'enter' in log.read_text())
    start = time.monotonic()
    os.kill(client.pid, signal.SIGSTOP)
    full = flood(BUSY)
    os.kill(client.pid, signal.SIGCONT)
    assert full is None, f'{full} motions fill the buffer of an app that is busy'
    session.input('button 1')
    session.input('button 0')

    def answered():
        assert client.poll() is None, 'the app lost its connection while it was busy'
        return 'press' in log.read_text() and 'release' in log.read_text()
    session.wait(answered)

    drawn = lambda: [line for line in log.read_text().splitlines() if line.startswith('size ')]
    fits = lambda: drawn()[-1] == 'size {width} {height}'.format(**window()['rectangle'])
    # A tile draws each new size once, and the last one when two come at once.
    beside, _ = session.start([session.env['HEADLESS_CLIENT_BIN']], 'beside')
    session.wait(lambda: window()['rectangle'] != box)  # until then the old size still fits
    for ratios in ['0.3'], ['0.6', '0.3', '0.6']:
        session.wait(fits)
        time.sleep(.2)
        before = len(drawn())
        for ratio in ratios:
            session.ipc('node', window()['id'], '-r', ratio)
        session.wait(fits)
        time.sleep(.2)  # nothing more may come
        assert fits() and len(drawn()) - before <= len(ratios), f'{ratios}: drew {drawn()[before:]}, not {window()["rectangle"]}'
    beside.kill()

    session.ipc('node', window()['id'], '-t', 'floating')
    session.wait(fits)
    before = len(drawn())
    os.kill(client.pid, signal.SIGSTOP)
    for grow in ('100', '-300'):
        session.ipc('node', window()['id'], '-z', 'right', grow, '0')
    box = window()['rectangle']
    frame = capture(session.env)
    right, middle = box['x'] + box['width'], box['y'] + box['height'] // 2
    old = pixel(frame, right - 5, middle), pixel(frame, right + 5, middle)
    os.kill(client.pid, signal.SIGCONT)
    session.wait(lambda: len(drawn()) >= before + 2)
    time.sleep(.5)  # nothing more may come
    assert window()['rectangle'] == box and len(drawn()) == before + 2, \
        f"{box} became {window()['rectangle']}, sizes {drawn()[before:][:6]} of {len(drawn()) - before}"
    assert old[0] != old[1], f'the old content {old[0]} stays outside the smaller window'

    # A window that the user made larger than the monitor stays so, also when its client rounds the size.
    cells, _ = session.start([session.env['HEADLESS_CLIENT_BIN']], 'cells', extra={
        'SHALE_HEADLESS_APP_ID': 'cells', 'SHALE_HEADLESS_POINTER': 'log', 'SHALE_HEADLESS_CELLS': '1'})
    session.wait(lambda: window('cells'))
    session.ipc('node', window('cells')['id'], '-t', 'floating')
    for width in 639, 1539:  # asked for 640, then for 639 + 905
        session.wait(lambda: window('cells')['rectangle']['width'] == width)
        session.ipc('node', window('cells')['id'], '-z', 'right', '905', '0')
    cells.kill()

    own, _ = session.start([session.env['DESKTOP_PROTOCOL_CLIENT_BIN']], 'own', pipe=True)

    def say(text, done=None):
        own.stdin.write(text)
        own.stdin.flush()
        while done and own.stdout.readline() != f'done {done}\n':
            assert own.poll() is None

    session.wait(lambda: window('desktop-protocol-test'))
    session.ipc('node', window('desktop-protocol-test')['id'], '-t', 'floating')
    say('geometry-redraw\n', 'geometry-redraw')
    say('geometry-pat')
    time.sleep(.1)  # the client waits for the end of the line, and does not read the new state
    session.ipc('node', window()['id'], '-f')
    say('tern\n', 'geometry-pattern')
    box = window('desktop-protocol-test')['rectangle']
    assert (box['width'], box['height']) == (320, 200), box

    session.ipc('config', 'border_width', '3')
    session.ipc('config', 'window_gap', '10')
    session.ipc('monitor', '-a', 'first-frames', 'far')
    session.ipc('desktop', '-f', 'first-frames')
    wrong = []
    for app, before in FIRST_FRAMES.items():
        for command in before:
            session.ipc(*command)
        _, sizes = session.start([session.env['HEADLESS_CLIENT_BIN']], app, extra={
            'SHALE_HEADLESS_APP_ID': app, 'SHALE_HEADLESS_POINTER': 'log'})
        if app == 'scratch':  # no query has it: the size that it keeps when it is shown
            session.wait(lambda: 'size ' in sizes.read_text())
            session.ipc('scratchpad', 'toggle', app)
            time.sleep(.2)
            if sizes.read_text().count('size ') != 1:
                wrong.append(f'{app}: drew {sizes.read_text().splitlines()}')
            session.ipc('scratchpad', 'hide', app)
            continue
        session.wait(lambda: window(app))
        if app == 'far':
            session.ipc('desktop', '-f', 'far')
        time.sleep(.2)  # nothing more may come
        got = {line for line in sizes.read_text().splitlines() if line.startswith('size ')}
        if got != {'size {width} {height}'.format(**window(app)['content_size'])} or len(got) != 1:
            wrong.append(f"{app}: drew {sorted(got)}, and is {window(app)['content_size']}")
        if app == 'full':
            session.ipc('node', window(app)['id'], '-c')
            session.wait(lambda: not window(app))
        if app == 'far':
            session.ipc('desktop', '-f', 'first-frames')
    assert not wrong, '\n'.join(wrong)
    session.ipc('node', window()['id'], '-f')

    os.kill(client.pid, signal.SIGSTOP)
    full = flood(LIMIT)
    os.kill(client.pid, signal.SIGCONT)
    assert full, f'{LIMIT} motions do not fill the buffer: it has no limit'
    session.wait(lambda: window() is None)
    print(f'slow client contract: PASS, full after {full} motions, {time.monotonic() - start:.1f} s', file=sys.stderr)
