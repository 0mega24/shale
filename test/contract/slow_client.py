#!/usr/bin/env python3
"""An app that does not read its events for a moment keeps its connection (shale-aanb). libwayland drops a
client whose event buffer is full, and the default of 4096 bytes is full after some seconds of pointer
motion. The buffer still has a limit: an app that never reads is dropped, so shale's memory is bounded.

A new window draws its first frame at the size of its place, wherever that is (shale-abk6.1).
A floating window that answers two resizes late keeps the last size, and its old content stays inside it.
One of the user that is larger than the monitor stays so when its client rounds the size.
One that is a tile for a moment has the size that its client draws. So has one after each small resize,
and its box does not tremble while the user makes it larger.
"""
import os
import select
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Keyboard, pixel  # noqa: E402
from stage import Stage  # noqa: E402
from stream import Stream  # noqa: E402

BUSY, STEP, LIMIT = 10000, 2000, 80000  # motions: 10 s of a 1000 Hz mouse; per command; over 1 MiB
CONFIG = '''config("corner.radius", 0)
rule("borderless", {border = false})
rule("floats", {state = "floating"})
rule("full", {state = "fullscreen"})
rule("far", {workspace = "far"})
for _, name in ipairs{"1", "first-frames", "far"} do workspace(name, {"HEADLESS-1"}) end
rule("scratch", {state = "scratch"})
'''
# app: what comes before it opens. Each one opens beside the ones before.
FIRST_FRAMES = {
    'alone': '', 'beside': '', 'below': '', 'preselected': 'ipc node -p west; ipc node -o 0.3', 'receptacle': 'ipc node -i',
    'borderless': '', 'floats': '', 'full': '', 'far': '', 'scratch': '', 'monocle': 'ipc subspace -l monocle'}


class Slow(Stage):
    def stop(self, client):
        os.kill(client.process.pid, signal.SIGSTOP)

    def go(self, client):
        os.kill(client.process.pid, signal.SIGCONT)

    def flood(self, count):
        """Returns the number of motions that filled the buffer of slow, or None."""
        x, y = self.at('slow', 100, 100)
        for sent in range(STEP, count + 1, STEP):
            self.keyboard(f'flood {STEP} {x} {y} {self.width} {self.height}')
            if 'Data too big for buffer' in self.log.read_text(errors='replace'):
                return sent
        return None

    def sizes(self, client, app):
        client('sync')
        return [tuple(map(int, event.split()[2:])) for event in client.events if event.startswith(f'size {app} ')]


with Slow(CONFIG) as stage:
    stage.keyboard = Keyboard(stage)
    stage.do('ipc monitor -f HEADLESS-1; ipc subspace -f 1')
    slow = stage.client()  # no name: a stage waits for the answers of the others
    slow('listen', 'pointer', 'sizes')
    slow('open', 'slow')
    size = lambda name='slow': tuple(stage.windows()[name]['box'][key] for key in ('width', 'height'))
    drawn = lambda: stage.sizes(slow, 'slow')
    fits = lambda: drawn()[-1] == size()

    stage.to('slow', 100, 100)
    stage.stop(slow)
    full = stage.flood(BUSY)
    stage.go(slow)
    assert full is None, f'{full} motions fill the buffer of an app that is busy'
    stage.do('press; release')
    stage.until(lambda: slow('sync') or {'press slow', 'release slow'} <= {*slow.events}, 'the click in the app that was busy')

    # A tile draws each new size once, and the last one when two come at once.
    beside = stage.client()
    beside('open', 'beside')
    for ratios in ['0.3'], ['0.6', '0.3', '0.6']:
        stage.until(fits, lambda: f'{size()}, last {drawn()[-1]}')
        time.sleep(.2)
        before = len(drawn())
        for ratio in ratios:
            stage.node('slow', '-r', ratio)
        stage.until(fits, lambda: f'{size()}, last {drawn()[-1]}')
        time.sleep(.2)  # nothing more may come
        assert fits() and len(drawn()) - before <= len(ratios), f'{ratios}: drew {drawn()[before:]}, not {size()}'
    beside('close', 'beside')

    stage.node('slow', '-t', 'floating')
    stage.until(fits, lambda: f'{size()}, last {drawn()[-1]}')
    before = len(drawn())
    stage.stop(slow)
    wide = size()[0]
    for grow in 100, -300:
        stage.node('slow', '-z', 'right', str(grow), '0')
        wide += grow
        assert size()[0] == wide, f'the box of a client that fills it waits: {size()}, not {wide}'
    box = stage.windows()['slow']['box']
    frame = stage.capture()
    right, middle = box['x'] + box['width'], box['y'] + box['height'] // 2
    old = pixel(frame, right - 9, middle), pixel(frame, right + 5, middle)
    stage.go(slow)
    stage.until(lambda: len(drawn()) >= before + 2, 'both sizes')
    time.sleep(.5)  # nothing more may come
    assert stage.windows()['slow']['box'] == box and len(drawn()) == before + 2, f'{box} became {size()}, sizes {drawn()[before:]}'
    assert old[0] != old[1], f'the old content {old[0]} stays outside the smaller window'

    # A window that the user made larger than the monitor stays so, also when its client rounds the size.
    stage.open('cells')
    stage.do('node cells -t floating; node cells -z right 905 0')
    for width in 1544, 2448:  # 640 and 905, then 905 more, in steps of 8
        stage.until(lambda: size('cells')[0] == width, lambda: f'a width of {width}, not {size("cells")}')
        stage.node('cells', '-z', 'right', '905', '0')
    # The border fits what the client drew. Small steps add up, and an edge that no step moves stays.
    stage.do('cells: close cells')
    stage.open('steps')
    stage.do('node steps -t floating')
    for side, step, widths in ('right', 3, (640, 640, 648, 648)), ('left', -3, (648, 648, 656, 656)):
        for width in widths:
            old = stage.windows()['steps']['box']
            stage.do(f'node steps -z {side} {step} 0')
            stage.until(lambda: size('steps')[0] == width, lambda: f'{side}: a width of {width}, not {size("steps")}')
            box = stage.windows()['steps']['box']
            assert box['x'] == old['x'] + (old['width'] - width if side == 'left' else 0), f'{side}: {old} became {box}'
    # The user pulls an edge out: the box never goes back to the whole cells, and the other edge stays.
    for x, step in (640, 3), (20, -3):
        stage.do(f'steps: sync; steps: sync; hand modifiers 64; to steps {x} 200; press 273; rest')  # at rest: it has answered
        watch = Stream(stage)
        for _ in range(40):
            stage.do(f'pointer_by {step} 0')
            time.sleep(.016)
        stage.do('release 273; hand modifiers 0; steps: sync')
        time.sleep(.2)
        boxes = []
        while select.select([watch.socket], [], [], 0)[0] or b'\n' in watch.buffer:
            boxes += [w['box'] for w in watch.read().get('windows', {}).values() if w['app_id'] == 'steps']
        watch.close()
        widths, still = [box['width'] for box in boxes], {box['x'] + (box['width'] if step < 0 else 0) for box in boxes}
        assert widths == sorted(widths) and widths[-1] >= widths[0] + 112 and len(still) == 1, f'{step}: {widths}, {still}'
    stage.do('steps: close steps')

    # Two resizes with other edges, before the client answers the first one: both count, and the left top corner stays.
    lazy = stage.client()  # no name: a stage waits for the answers of the others
    lazy('open', 'lazy')
    stage.wait(lambda: 'lazy' in stage.windows(), 'the window lazy')
    stage.do('node lazy -t floating; node lazy -z right 3 0')
    lazy('sync')
    stage.do('node lazy -z bottom 0 3')
    lazy('sync')
    place = lambda: tuple(stage.windows()['lazy']['box'].values())
    stage.until(lambda: place()[2:] == (640, 435), lambda: f'lazy: {place()}')
    corner = place()[:2]
    DRAGS = ('hand modifiers 64; to lazy 630 200; press 273; pointer_by 100 0; release 273; '
             'to lazy 630 {below}; press 273; pointer_by 0 40; release 273; hand modifiers 0')
    for steps, want in ('node lazy -z right 200 0; node lazy -z bottom 0 100', (840, 535)), (DRAGS, (936, 575)):
        stage.stop(lazy)
        for step in steps.format(below=place()[3] - 10).split('; '):
            stage.do(step)
            assert place()[:2] == corner, f'{step}: the corner went from {corner} to {place()}'
        stage.go(lazy)
        stage.until(lambda: place() == corner + want, lambda: f'{steps}: {place()}, not {corner + want}')
    lazy('close', 'lazy')
    stage.do('ipc config border_width 3')

    # In the scratchpad it stays in the middle, as it opens, comes again, and on another scale.
    in_front = lambda: next(tuple(w['box'].values()) for w in stage.state().windows.values() if w['app_id'] == 'steps')
    stage.do('ipc rule -a steps state=scratch size=643x400')
    stage.named['steps']('open', 'steps')
    for scale, fits in ('1', (1600, 160, 638, 400)), ('1', (1600, 160, 638, 400)), ('1.25', (1472, 88, 638, 400)), ('1', (1600, 160, 638, 400)):
        stage.do(f'ipc monitor HEADLESS-2 --scale {scale}; ipc scratchpad toggle steps')
        stage.until(lambda: in_front() == fits, lambda: f'scale {scale}: {in_front()}, not {fits}')
        stage.do('ipc scratchpad toggle steps')
    stage.do('steps: close steps; ipc rule -r all')

    # A tile for a moment: the client is asked for the size that it had, and draws nothing new.
    stage.open('again')
    stage.node('again', '-t', 'floating')
    stage.until(lambda: size('again')[0] == 638, lambda: f'a width of 638, not {size("again")}')  # 640 in steps of 8
    before = stage.windows()['again']['box']
    stage.stop(stage.named['again'])
    stage.do('node again -t tiled; node again -t floating')
    stage.go(stage.named['again'])
    stage.do('again: sync')
    time.sleep(.3)  # nothing more may come
    assert stage.windows()['again']['box'] == before, f'{before} became {stage.windows()["again"]["box"]}'
    stage.do('again: close again; ipc config window_gap 10; ipc subspace -f first-frames')

    wrong = []
    for app, steps in FIRST_FRAMES.items():
        stage.do(steps)
        client = stage.client()
        client('listen', 'sizes')
        client('open', app)
        if app == 'scratch':  # it keeps its size when it is shown
            stage.do('ipc scratchpad toggle scratch')
        if app == 'far':
            stage.do('ipc subspace -f far')
        time.sleep(.2)  # nothing more may come
        got, place = stage.sizes(client, app), None
        if app == 'scratch':
            stage.do('ipc scratchpad hide scratch')
        else:
            place = stage.root(stage.windows()[app]['id'])['content_size']
        if len(got) != 1 or place and (got[0][0] & ~7, got[0][1]) != (place['width'], place['height']):
            wrong.append(f'{app}: drew {got}, and is {place}')
        if app == 'full':
            client('close', app)
        if app == 'far':
            stage.do('ipc subspace -f first-frames')
    assert not wrong, '\n'.join(wrong)

    stage.do('node slow -f')
    stage.to('slow', 100, 100)
    stage.stop(slow)
    full = stage.flood(LIMIT)
    stage.go(slow)
    assert full, f'{LIMIT} motions do not fill the buffer: it has no limit'
    stage.until(lambda: 'slow' not in stage.windows(), 'the end of slow')
    stage.keyboard.close()
