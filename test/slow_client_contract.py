#!/usr/bin/env python3
"""An app that does not read its events for a moment keeps its connection (shale-aanb). libwayland drops a
client whose event buffer is full, and the default of 4096 bytes is full after some seconds of pointer
motion. The buffer still has a limit: an app that never reads is dropped, so shale's memory is bounded.

A floating window that answers two resizes late keeps the last size.
One of the user that is larger than the monitor stays so when its client rounds the size.
One that sets its own size gets it, also when a new state (here the lost focus) is on its way to it.
"""
import json
import os
import signal
import sys
import time
from desktop_session import DesktopSession

BUSY, STEP, LIMIT = 10000, 2000, 80000  # motions: 10 s of a 1000 Hz mouse; per command; over 1 MiB

with DesktopSession('config("border_width", 0)\n') as session:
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

    session.ipc('node', window()['id'], '-t', 'floating')
    drawn = lambda: [line for line in log.read_text().splitlines() if line.startswith('size ')]
    fits = lambda: drawn()[-1] == 'size {width} {height}'.format(**window()['rectangle'])
    session.wait(fits)
    before = len(drawn())
    os.kill(client.pid, signal.SIGSTOP)
    for grow in ('100', '-40'):
        session.ipc('node', window()['id'], '-z', 'right', grow, '0')
    box = window()['rectangle']
    os.kill(client.pid, signal.SIGCONT)
    session.wait(lambda: len(drawn()) >= before + 2)
    time.sleep(.5)  # nothing more may come
    assert window()['rectangle'] == box and len(drawn()) == before + 2, \
        f"{box} became {window()['rectangle']}, sizes {drawn()[before:][:6]} of {len(drawn()) - before}"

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

    os.kill(client.pid, signal.SIGSTOP)
    full = flood(LIMIT)
    os.kill(client.pid, signal.SIGCONT)
    assert full, f'{LIMIT} motions do not fill the buffer: it has no limit'
    session.wait(lambda: window() is None)
    print(f'slow client contract: PASS, full after {full} motions, {time.monotonic() - start:.1f} s', file=sys.stderr)
