#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A window on a hidden workspace draws only while something asks for it. The Overview asks
for each card, on all monitors, and gets at most overview.card_fps frames, also from a client that paces itself
with FIFO. A recording asks too and has no such limit. While the session is locked nobody can ask."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, Session  # noqa: E402

FPS = 20
HIDDEN = {'b': 'HEADLESS-1', 'd': 'HEADLESS-2'}  # workspace, and its window of the same name
CONFIG = f'config("overview.card_fps", {FPS})\n' + ''.join(f'rule("{d}", {{workspace = "{d}"}})\n' for d in 'abcd')
CONFIG += ''.join(f'workspace("{name}", {{"HEADLESS-{i}"}})\n' for i, names in ((1, 'ab'), (2, 'cd')) for name in names)

with Session(CONFIG, WLR_HEADLESS_OUTPUTS='2') as session:
    client = session.client()
    for name in 'abcd':
        client('open', name)
    assert {w['app_id'] for w in session.state().listed() if not w['visible']} == set(HIDDEN)

    def frame(name, why):
        session.wait(lambda: client.take(f'frame {name}'), f'a frame of {name}: {why}')

    def drawn():
        """The frames of the monitors, once they stand still."""
        before = None
        while before != (before := session.query('--perf')['frames']):
            time.sleep(.1)
        return before

    def asleep(why):
        """New content of a hidden window gets no answer, and no monitor draws for it."""
        before = drawn()
        for name in HIDDEN:
            client('draw', name)
        time.sleep(.5)
        client('sync')
        assert not any(client.take(f'frame {name}') for name in HIDDEN), f'a hidden window draws {why}'
        assert drawn() == before, f'a monitor draws for a hidden window {why}'

    def overview(verb):
        session.ipc('overview', verb)
        time.sleep(.5)  # the end of the animation has no event

    def seconds(count, act):
        start = time.monotonic()
        act(count)
        return time.monotonic() - start

    def forget():
        """The frames of before: else the next one that is waited for costs no time."""
        while client.take('frame b'):
            pass

    def draws(count):
        for _ in range(count):
            forget()
            client('draw', 'b')
            frame('b', 'while something asks')

    def flips(count):
        forget()
        client('flip', 'b', str(count))
        frame('b', 'the last of a FIFO queue')

    asleep('though nobody asks')
    overview('open')
    for name in HIDDEN:
        frame(name, 'its card is shown')
    def built():
        perf = session.query('--perf')
        return perf['card_rebuilds'], perf['card_textures']
    draws(2)
    cards = built()
    for act in draws, flips:
        took = seconds(FPS, act)
        assert took > .9 * (FPS - 1) / FPS, f'{FPS} frames in {took:.2f} s, for {FPS} in a second'
    assert built() == cards, 'new content of the same size builds the card or its texture again'
    overview('close')
    asleep('after the Overview closed')

    # A window that was on its monitor once is no different
    for workspace in ('b', 'a'):
        session.ipc('subspace', '-f', f'HEADLESS-1/{workspace}')
    frame('b', 'it was shown')
    overview('open')
    frame('d', 'its card is shown')
    for act in draws, flips:
        took = seconds(FPS, act)
        assert took > .9 * (FPS - 1) / FPS, f'shown once: {FPS} frames in {took:.2f} s, for {FPS} in a second'
    overview('close')
    asleep('that was shown once')

    session.x11_display()
    x11 = session.client('X11_TEST_CLIENT_BIN')
    x11('open', 'd')
    session.wait(lambda: x11.take('mapped d'), 'the X11 window')
    session.wait(lambda: len(session.state().listed()) == 5, 'shale to have it')
    session.ipc('overview', 'open')
    x11('unmap', 'd')  # its card stays until the animation ends
    time.sleep(.5)
    overview('close')
    x11.kill()

    client('capture', 'b')
    frame('b', 'it is recorded')
    session.ipc('config', 'overview.card_fps', '1')
    overview('open')
    for act in draws, flips:
        took = seconds(FPS, act)
        assert took < .9 * (FPS - 1), f'a recording has the limit of a preview: {FPS} frames in {took:.2f} s'  # with it they take a second each
    frame('d', 'its card is shown')

    locker = session.client()
    locker('lock')
    session.wait(lambda: locker.take('locked'), 'the lock')
    asleep('under the lock')
    try:
        session.ipc('overview', 'open')
        raise AssertionError('the Overview opens under the lock')
    except Failed:
        pass
    client.kill()
    locker('unlock')
