#!/usr/bin/env python3
"""The zoom of a monitor: a finger and the pointer reach what the picture shows under them, the view follows the pointer,
and the lock ends it (shale-t26a.16)."""
import itertools
import os
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed  # noqa: E402
from stage import FAKES, Stage  # noqa: E402

BLACK, GREY, WHITE = '000000', '808080', 'ffffff'
MONITOR, OTHER = 'HEADLESS-1', 'HEADLESS-2'
SHAPES = ((1, 'normal'), (1.5, 'normal'), (1, '90'), (1.5, '270'), (1.25, '180'))


class Glass(Stage):
    def zoom(self, level, monitor=MONITOR, **options):
        for name, value in options.items():
            self.ipc('config', f'zoom.{name}', str(value))
        self.ipc('monitor', monitor, '--zoom', str(level))

    def level(self):
        """How much larger the picture is now, by a finger 400 pixels from the pointer at 10, 10 in the window a."""
        x, y = self.at('a', 10, 10)
        self.tap(x + 400, y)
        return 400 / (self.reached('a')[0] - 10)

    def sleeps(self):
        """No frame and no timer: a move that never ends draws nothing, and wakes shale each 4 ms."""
        def woken():
            return int(Path(f'/proc/{self.server.pid}/status').read_text().split('\nvoluntary_ctxt_switches:')[1].split()[0])

        def quiet():
            before = woken()
            time.sleep(.3)  # the time in which nothing is to happen
            return woken() - before < 20
        self.still()
        self.until(quiet, 'shale to sleep')

    def corner(self):
        """Where the view of a fullscreen a starts now."""
        self.tap(0, 0)
        return self.reached('a')


def near(got, want):
    return got is not None and all(abs(g - w) <= 1 for g, w in zip(got, want))


def shapes(stage):
    """A window at each level: what the picture shows next to its corner, and what a finger there reaches."""
    stage.open('a', 'touch')
    stage.do('node a -t floating')
    for scale, transform in SHAPES:
        stage.ipc('monitor', MONITOR, '--scale', str(scale), '--transform', transform)
        stage.measure()
        x, y = stage.at('a', 0, 0)
        stage.do(f'node a -v {160 - x} {160 - y}; rest')  # whole pixels at each scale, with room on the glass
        for level in (1, 1.5, 2, 8):
            x, y = stage.at('a', 10, 10)
            stage.move(x, y)
            stage.zoom(level)
            for dx, dy in ((-8, -8), (-12, -8), (-8, -12), (0, -5)):  # from the pointer, in pixels of the window
                place, inside = (x + dx * level, y + dy * level), min(dx, dy) > -10
                what = f'level {level}, scale {scale}, {transform}, {dx} {dy} from the pointer'
                area = stage.in_buffer(MONITOR, place[0] - 1, place[1] - 1, 2, 2)
                color = GREY if inside else BLACK
                stage.until(lambda: stage.look(MONITOR, *area) == color, lambda: f'{what}: {stage.look(MONITOR, *area)}')
                if FAKES:
                    stage.tap(*place)
                    got = stage.reached('a')
                    assert near(got, (10 + dx, 10 + dy)) if inside else got is None, f'{what}: the finger reached {got}'
            stage.zoom('off')
    stage.ipc('monitor', MONITOR, '--scale', '1', '--transform', 'normal')
    stage.measure()


def corners(stage):
    """The pointer in each corner of a turned monitor: rounding put the view a hair beside the picture, and wlroots stops then."""
    for transform, scale in itertools.product(('90', '180', '270'), (1.1, 1.25, 1.3333, 1.5)):
        stage.ipc('monitor', MONITOR, '--scale', str(scale), '--transform', transform)
        stage.measure()
        box = next(m['box'] for m in stage.state().monitors.values() if m['connector'] == MONITOR)
        stage.zoom(3)
        for x, y in itertools.product((0, box['width'] - 1), (0, box['height'] - 1)):
            stage.move(x, y)
            stage.capture()
        stage.zoom('off')
    stage.ipc('monitor', MONITOR, '--scale', '1', '--transform', 'normal')
    stage.measure()


def view(stage):
    """The part that shows, by a finger in the corner of the glass."""
    stage.do('node a -t fullscreen; rest')
    stage.move(0, 0)
    stage.zoom(4)
    # Its part is 320x180, and the pointer keeps 64 and 36 from its edges
    for pointer, corner in (((0, 0), (0, 0)), ((200, 100), (0, 0)), ((300, 100), (44, 0)), ((290, 100), (44, 0)),
                            ((100, 100), (36, 0)), ((640, 360), (384, 216)), ((1279, 719), (960, 540))):
        stage.move(*pointer)
        stage.tap(0, 0)
        got = stage.reached('a')
        assert near(got, corner), f'the pointer at {pointer}: the view starts at {got}, not {corner}'
    stage.tap(1280, 720)
    assert near(stage.reached('a'), (1279, 719))
    # The pointer on the other monitor moves nothing, and nothing is larger there
    b = stage.start('b', 'touch')
    stage.ipc('monitor', OTHER, '-f')
    b('open', 'b')
    stage.wait(lambda: 'b' in stage.windows(), 'the window b')
    stage.do('node b -t fullscreen; rest')
    stage.move(1900, 300)
    stage.tap(0, 0)
    assert near(stage.reached('a'), (960, 540))
    stage.tap(1280 + 500, 300, OTHER)
    assert near(stage.reached('b'), (500, 300))
    # A step around the middle of the view
    stage.zoom('-')
    stage.tap(640, 360)
    assert near(stage.reached('a'), (1097, 617)), 'the view is no more in the middle, at the corner of the monitor'


def ends(stage):
    """What turns it off, and what it takes."""
    def level(want, why):
        stage.tap(640, 0)
        got = stage.reached('a')
        assert near(got, (640 / want, 0)), f'{why}: {got}'
    stage.move(0, 0)
    stage.zoom('off')
    for _ in range(20):
        stage.zoom('+')
    level(8, 'many steps')
    stage.ipc('config', 'zoom.max', '3')
    level(3, 'a smaller zoom.max')
    for wrong in ('4', '0.5', 'x', 'nan', '2x'):
        try:
            stage.zoom(wrong)
        except Failed:
            continue
        raise AssertionError(f'zoom {wrong} is taken')
    for _ in range(20):
        stage.zoom('-')
    level(1, 'many steps back')
    stage.zoom(3)
    locker = stage.client()
    locker('lock')
    stage.wait(lambda: locker.take('locked'), 'the lock')
    try:
        stage.zoom(2)
    except Failed:
        pass
    else:
        raise AssertionError('a zoom of the lock')
    locker('unlock')
    locker.kill()
    level(1, 'after the lock')
    stage.zoom(3)
    stage.ipc('monitor', MONITOR, '--enabled', 'false')
    stage.ipc('monitor', MONITOR, '--enabled', 'true', '--pos', '-1280,0')
    stage.do('rest')
    stage.tap(-640, 0)
    assert near(stage.reached('a'), (640, 0)), 'after the monitor was off'


def captures(stage):
    """A picture of the monitor and a mirror have the zoom, a picture of the window has not."""
    stage.do('node a -t floating; rest')
    x, y = stage.at('a', 0, 0)
    stage.do(f'node a -v {200 - x} {200 - y}; rest; a: blink a')  # its edge passes the area below when the view moves
    x, y = stage.at('a', 60, 60)
    stage.move(x, y)
    stage.zoom(4)
    mark = stage.in_buffer(MONITOR, x - 78, y - 78, 28, 60)  # 8x16 pixels at 40, 40 of the window
    recorder = stage.client()
    recorder('watch', OTHER, *map(str, mark))  # before it is a mirror, which is no monitor for a client
    stage.ipc('monitor', OTHER, '--mirror', MONITOR)
    stage.until(lambda: stage.look(MONITOR, *mark) == WHITE, 'the zoom in a picture of the monitor')
    stage.wait(lambda: recorder.take(f'watch {OTHER} {WHITE}'), lambda: f'the zoom in the mirror, not {recorder.events}')
    recorder.kill()
    assert stage.look('a', 40, 40, 8, 16) == WHITE and stage.look('a', 50, 40, 30, 60) == GREY, 'the picture of the window'
    stage.ipc('monitor', OTHER, '--mirror', 'off')
    # A recorder that waits for a change gets each one, and makes the monitor draw nothing (shale-ihjz.9)
    waits = subprocess.Popen([os.environ['SCREENCOPY_CLIENT_BIN'], MONITOR, '--damage', '--area', *map(str, mark),
                              '--frames', '100000'], env=stage.env, stdout=subprocess.PIPE, text=True)

    def waited(color):
        while (line := waits.stdout.readline()) != f'color {color}\n':
            assert line, f'the recorder ended before {color}'
    waited(WHITE)
    stage.still()
    for color in GREY, WHITE:
        stage.do('a: blink a')
        waited(color)
        stage.still()
    for smoothing, place in (0, x + 40), (100, x):  # the view goes with the pointer, at once and by and by
        before = stage.look(MONITOR, *mark)
        stage.ipc('config', 'zoom.follow', 'center' if smoothing == 0 else 'edge')
        stage.ipc('config', 'zoom.smoothing', str(smoothing))
        stage.move(place + (300 if smoothing else 0), y)
        stage.until(lambda: stage.look(MONITOR, *mark) != before, 'another part')
        stage.still()
        waited(stage.look(MONITOR, *mark))
    stage.ipc('config', 'zoom.smoothing', '0')
    waits.kill()
    waits.wait()
    stage.zoom('off')
    stage.do('a: blink a')


def moves(stage):
    """In the middle of a move a finger reaches what the picture shows, and a new target starts from there."""
    x, y = stage.at('a', 0, 0)
    stage.do(f'node a -v {320 - x} {160 - y}; rest')  # so far from the edge the pointer moves no view
    x, y = stage.at('a', 10, 10)
    stage.move(x, y)
    stage.zoom(2)
    stage.zoom(8, duration_ms=4000, curve='linear')
    seen, tries = set(), 1
    while seen != {BLACK, GREY}:  # next to the left edge of the window, which is there at level 4
        before = stage.level()
        if before > 7.9:  # a picture took longer than the rest of the move
            assert tries < 5, f'in {tries} moves only {seen} was seen in the middle'
            tries += 1
            stage.zoom(2, duration_ms=0)
            stage.zoom(8, duration_ms=4000, curve='linear')
            continue
        color = stage.look(MONITOR, *stage.in_buffer(MONITOR, x - 41, y, 2, 2))
        after = stage.level()
        assert before <= after + .1, f'from level {before} to {after}'
        if before > 4.3 or after < 3.7:
            want = GREY if before > 4 else BLACK
            assert color == want, f'between level {before} and {after}: {color}, not {want}'
            seen.add(color)
    # This curve alone needs 6 seconds for the first half level: a held key goes on with the speed that it has. The row has
    # its own move: the one above is near its end when a look took long
    stage.zoom(2, duration_ms=0)
    stage.zoom(8, duration_ms=4000, curve='linear')
    looks, start = [], time.monotonic()

    def look():
        looks.append((round(time.monotonic() - start, 2), round(stage.level(), 2)))
        return looks[-1][1]

    def way():  # some 40 of them
        return f'by second and level {looks[::len(looks) // 40 + 1]}'
    stage.until(lambda: look() > 2.5, lambda: f'the first move, {way()}')
    before, turn = looks[-1][1], time.monotonic()
    stage.zoom(7.9, duration_ms=10000, curve='cubic-bezier(0.9,0,1,0.1)')
    stage.until(lambda: look() > before + .5, lambda: f'the speed of the move before {before}, {way()}')
    assert time.monotonic() - turn < 4, f'it stopped at the new target, and started again, {way()}'
    before = stage.level()
    stage.zoom(2)
    got = stage.level()
    assert 3 < got < before + 2, f'a new target: from level {before} to {got}'
    stage.zoom('+')
    stage.zoom('+')
    stage.zoom('+', duration_ms=0)
    assert abs(stage.level() - 3.5) < .1, 'three steps from the target 2, and without a duration it is there at once'
    # The picture is never smaller than the monitor: not when a new target comes near the end of the way out, where the
    # speed goes on for a while, and not with a curve that goes past its end
    def never_below_1(what):
        start = time.monotonic()
        while time.monotonic() - start < 2:
            assert (got := stage.level()) > .99, f'{what}: level {got}'
        stage.zoom('off', duration_ms=0)
    # And never larger than zoom.max, when the new target is behind it
    stage.zoom(2, duration_ms=0)
    stage.zoom(8, duration_ms=3000, curve='linear')
    stage.until(lambda: stage.level() > 6.5, 'the end of the way in')
    stage.zoom(6, duration_ms=10000)
    start = time.monotonic()
    while time.monotonic() - start < 2:
        assert (got := stage.level()) < 8.3, f'a new target near the end of the way in: level {got}'
    stage.zoom(8, duration_ms=0)
    stage.zoom('off', duration_ms=3000, curve='linear')
    stage.until(lambda: stage.level() < 1.5, 'the end of the way out')
    stage.zoom(2, duration_ms=10000)
    never_below_1('a new target near the end of the way out')
    stage.zoom(2)
    stage.zoom('off', duration_ms=2500, curve='cubic-bezier(0,3,1,3)')
    never_below_1('a curve that goes past its end')
    # What ends it does so at once
    stage.zoom(8, duration_ms=10000)
    locker = stage.client()
    locker('lock')
    stage.wait(lambda: locker.take('locked'), 'the lock')
    locker('unlock')
    locker.kill()
    assert abs(stage.level() - 1) < .1, 'after the lock in the middle of a move'
    stage.zoom(8, duration_ms=300)
    stage.until(lambda: abs(stage.level() - 8) < .3, 'the end of a move')
    stage.zoom('off')
    stage.until(lambda: abs(stage.level() - 1) < .01, 'the way back')
    stage.sleeps()
    stage.ipc('config', 'zoom.duration_ms', '0')


def follows(stage):
    """The view goes after the pointer: late, never so late that the pointer leaves it, and it arrives."""
    stage.move(0, 0)
    stage.zoom(4, duration_ms=0, smoothing=10000)
    stage.move(900, 360)  # the edge of the view is to be 64 and 36 from it, and is never closer than 16 and 9
    stage.until(lambda: stage.corner()[0] > 1, 'the next frame')
    last = (595, 188)
    for _ in range(5):
        got = stage.corner()
        assert last[0] <= got[0] < 643 and last[1] <= got[1] < 215, f'the view is at {got}, after {last}'
        last = got
    stage.ipc('config', 'zoom.smoothing', '0')
    assert near(stage.corner(), (644, 216)), 'without the smoothing it is there at once'
    stage.ipc('config', 'zoom.follow', 'center')
    assert near(stage.corner(), (740, 270)), 'the pointer in the middle'
    for pointer, corner in (((890, 350), (730, 260)), ((20, 700), (0, 540))):
        stage.move(*pointer)
        assert near(stage.corner(), corner), f'the pointer at {pointer}, in the middle: {corner}'
    stage.ipc('config', 'zoom.smoothing', '300')
    stage.move(900, 360)
    stage.until(lambda: near(stage.corner(), (740, 270)), 'the view to arrive')
    stage.sleeps()
    stage.zoom('off', smoothing=0, follow='edge')


with Glass('config{["animation.profile"] = "none", ["zoom.max"] = 8}') as stage:
    shapes(stage)
    corners(stage)
    if FAKES:
        captures(stage)
        moves(stage)
        view(stage)
        follows(stage)
        ends(stage)
