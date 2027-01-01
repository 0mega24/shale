#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The zoom of the desktop: a finger and the pointer reach what the picture shows under them, the view follows the pointer
over all monitors, and the lock ends it."""
import os
import subprocess
import sys
import time
from itertools import product
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, share  # noqa: E402
from stage import FAKES, Stage  # noqa: E402

BLACK, GREY, WHITE = '000000', '808080', 'ffffff'
MONITOR, OTHER = 'HEADLESS-1', 'HEADLESS-2'
# At the scale of each turn, rounding puts the view in the last corner a hair beside the picture
SHAPES = ((1, 'normal'), (1.5, 'normal'), (1.3333, '90'), (1.25, '180'), (1.5, '270'))


class Glass(Stage):
    def zoom(self, level, **options):
        for name, value in options.items():
            self.ipc('config', f'zoom.{name}', str(value))
        self.ipc('monitor', '--zoom', str(level))

    def alone(self, alone=True):
        """The desktop is the first monitor, or both."""
        self.ipc('monitor', OTHER, '--enabled', 'false' if alone else 'true')
        self.ipc('monitor', MONITOR, '-f')
        self.measure()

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
    for scale, transform in SHAPES:
        stage.ipc('monitor', MONITOR, '--scale', str(scale), '--transform', transform)
        stage.measure()
        x, y = stage.at('a', 0, 0)
        stage.do(f'node a -v {160 - x} {160 - y}; rest')  # whole pixels at each scale, with room on the glass
        for level in (1.5, 8):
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
        box = next(m['box'] for m in stage.state().monitors.values() if m['connector'] == MONITOR)
        stage.zoom(3)
        stage.move(box['width'] - 1, box['height'] - 1)
        stage.capture()  # wlroots stops at a view beside the picture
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


def captures(stage):
    """A picture of the monitor and a mirror have the zoom, a picture of the window has not."""
    stage.do('node a -t floating; rest')
    x, y = stage.at('a', 0, 0)
    stage.do(f'node a -v {600 - x} {200 - y}; rest; a: blink a')  # its edge passes the area below when the view moves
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
    # A recorder that waits for a change gets each one, and makes the monitor draw nothing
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
        stage.move(place + (1000 if smoothing else 0), y)  # the second time to the other monitor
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


# Where the second monitor is, with its scale: beside and lower, apart from the first with a gap, turned at the left
PLACES = (('1280,200', 1.5, 'normal'), ('1500,0', 1, 'normal'), ('-360,-200', 2, '90'))


class Desk(Glass):
    """Both monitors, with what each place of the desktop shows without the zoom."""
    def remember(self):
        self.boxes = {m['connector']: (m['box'], m['scale']) for m in self.state().monitors.values()}
        self.plain = {name: self.capture(name) for name in self.boxes}
        x, y = (min(box[axis] for box, _ in self.boxes.values()) for axis in 'xy')
        self.all = (x, y, *(max(box[axis] + box[size] for box, _ in self.boxes.values()) - start
                            for axis, size, start in (('x', 'width', x), ('y', 'height', y))))

    def monitor_at(self, x, y):
        return next((name for name, (box, _) in self.boxes.items()
                     if 0 <= x - box['x'] < box['width'] and 0 <= y - box['y'] < box['height']), None)

    def without_zoom(self, x, y):
        """The color there, black in a gap, and None next to another color."""
        name = self.monitor_at(x, y)
        colors = set()
        for dx, dy in product((-2, -1, 0, 1, 2), repeat=2):
            if self.monitor_at(x + dx, y + dy) != name:
                return None
            if name is None:
                colors.add(bytes(3))
                continue
            (box, scale), (width, _, pixels) = self.boxes[name], self.plain[name]
            at = 3 * (int((y + dy - box['y']) * scale) * width + int((x + dx - box['x']) * scale))
            colors.add(pixels[at:at + 3])
        return colors.pop() if len(colors) == 1 else None

    def larger(self, what, view, level):
        """Each glass shows its part of the one larger picture, from this corner of the desktop on."""
        seen = {}
        for name, (box, scale) in self.boxes.items():
            width, height, pixels = self.capture(name)
            for px in range(7, width, 31):
                for py in range(7, height, 29):
                    x = view[0] + (box['x'] - self.all[0] + (px + .5) / scale) / level
                    y = view[1] + (box['y'] - self.all[1] + (py + .5) / scale) / level
                    want = self.without_zoom(x, y)
                    got = pixels[3 * (py * width + px):][:3]
                    assert want in (None, got), f'{what}: {name} at {px},{py} shows {x:.1f},{y:.1f} as {got.hex()}, not {want.hex()}'
                    seen.setdefault(want, set()).add((name, self.monitor_at(x, y)))
        return seen

    def corner_for(self, level, pointer, start):
        """Where a view that began here goes for the pointer: 20 % of it stay around the pointer, and it ends at the edges.
        A pointer that would be in a gap goes straight towards its place without the zoom, until it is on a monitor."""
        def axis(at, begin, all_from, all_size):
            size = all_size / level
            kept = min(at - .2 * size, max(at - .8 * size, begin))
            return max(all_from, min(kept, all_from + all_size - size))
        view = tuple(axis(pointer[i], start[i], self.all[i], self.all[i + 2]) for i in (0, 1))
        glass = tuple(self.all[i] + (pointer[i] - view[i]) * level for i in (0, 1))
        for step in range(10001):
            shown = tuple(glass[i] + (pointer[i] - glass[i]) * step / 10000 for i in (0, 1))
            if self.monitor_at(*shown) is not None:
                self.gaps += step > 0
                return tuple(pointer[i] - (shown[i] - self.all[i]) / level for i in (0, 1))
        raise AssertionError(f'{pointer} is on no monitor')


def desktop(stage):
    """The monitors show one picture: over the edge between them, at each scale, and black where the layout has a gap."""
    stage.do('a: blink a')
    stage.ipc('monitor', OTHER, '-f')
    stage.open('b', 'touch')
    stage.do('node b -t floating; b: blink b')
    stage.ipc('monitor', MONITOR, '--position', '0,0')
    stage.gaps = 0
    for place, scale, turned in share(PLACES):
        stage.ipc('monitor', OTHER, '--scale', str(scale), '--transform', turned, '--position', place)
        stage.measure()
        box = next(m['box'] for m in stage.state().monitors.values() if m['connector'] == OTHER)
        # a lies over the edge where the two monitors touch, or ends at the gap
        for name, left, top in (('a', 1000 if box['x'] > 0 else 60, 300 if box['x'] > 0 else 40), ('b', box['x'] + 200, box['y'] + 120)):
            x, y = stage.at(name, 0, 0)
            stage.do(f'node {name} -v {left - x} {top - y}')
        stage.do('rest')
        middle = 640, 360
        stage.move(*middle)
        stage.still()
        stage.remember()
        for level in (1.5, 3):
            stage.zoom(level)
            levels = {m['zoom'] for m in stage.state().monitors.values()}
            assert levels == {level}, f'the stream has the levels {levels}'
            foreign = set()
            # From the first monitor over the edge, or the gap, into the other one
            goal = box['x'] + box['width'] / 2, box['y'] + box['height'] / 2
            for step in (.3, .6, .8, 1):
                pointer = tuple(round(middle[i] + (goal[i] - middle[i]) * step) for i in (0, 1))
                if stage.monitor_at(*pointer) is None:
                    continue
                stage.zoom('off')
                stage.move(*pointer)
                stage.still()
                stage.remember()  # the pointer is a part of the picture
                stage.move(*middle)
                stage.zoom(level)
                start = tuple(middle[i] - (middle[i] - stage.all[i]) / level for i in (0, 1))
                stage.move(*pointer)
                view = stage.corner_for(level, pointer, start)
                stage.still()
                what = f'{OTHER} at {place}, scale {scale}, level {level}, the pointer at {pointer}'
                seen = stage.larger(what, view, level)
                foreign |= {pair for pairs in seen.values() for pair in pairs if pair[0] != pair[1]}
                if FAKES:
                    fingers(stage, what, view, level)
            assert any(there is not None for _, there in foreign), f'{OTHER} at {place}, level {level}: no glass shows another monitor'
            stage.zoom('off')
        assert stage.gaps or place != '1500,0', 'the pointer never came to the gap'


def fingers(stage, what, view, level):
    """A finger reaches the window that its glass shows there, also one of the other monitor."""
    for name, (box, _) in stage.boxes.items():
        for part in (.15, .5, .85):
            glass = box['x'] + round(box['width'] * part), box['y'] + round(box['height'] * part)
            place = tuple(view[i] + (glass[i] - stage.all[i]) / level for i in (0, 1))
            stage.tap(*glass, name)
            stage.settle()
            got = [(window, *map(float, event.split()[-2:])) for window in 'ab' for event in stage.named[window].events
                   if event.startswith('down')]
            stage.forget()
            want, edge = [], len({stage.monitor_at(place[0] + by, place[1] + by) for by in (-1, 0, 1)}) > 1
            for window in 'ab' if stage.monitor_at(*place) is not None else '':
                at = stage.windows()[window]['box']
                x, y = place[0] - at['x'], place[1] - at['y']
                edge |= -4 < x < at['width'] + 4 and -4 < y < at['height'] + 4 and not (4 < x < at['width'] - 4 and 4 < y < at['height'] - 4)
                if 4 < x < at['width'] - 4 and 4 < y < at['height'] - 4:
                    want.append((window, x, y))
            if edge:
                continue
            assert len(got) == bool(want) and all(any(g[0] == w[0] and near(g[1:], w[1:]) for w in want) for g in got), \
                f'{what}: a finger at {glass} reached {got}, not {want}'


def shared(stage):
    """The first glass shows a window of the other monitor: in pictures and for recorders, and when that monitor sleeps or goes."""
    stage.ipc('config', 'monitor.primary', MONITOR)
    stage.ipc('monitor', OTHER, '-f')
    stage.open('b', 'touch')
    stage.do('node b -t floating; rest')
    x, y = stage.at('b', 0, 0)
    stage.do(f'node b -v {1400 - x} {200 - y}; rest')
    x, y = stage.at('a', 0, 0)
    stage.do(f'node a -v {100 - x} {100 - y}; rest')
    stage.move(2400, 300)
    stage.zoom(2)  # the first glass shows 1200,150 to 1840,510
    spot = 596, 296, 8, 8  # at 100, 100 in b

    def shows(color, why):
        stage.until(lambda: stage.look(MONITOR, *spot) == color, f'{color}: {why}')
    shows(GREY, 'b of the other monitor')
    # A recorder that waits for a change gets one of the other monitor, and a monitor draws nothing for it
    mark = 482, 182, 12, 28  # inside of what blinks
    recorder = subprocess.Popen([os.environ['SCREENCOPY_CLIENT_BIN'], MONITOR, '--damage', '--area', *map(str, mark),
                                 '--frames', '100000'], env=stage.env, stdout=subprocess.PIPE, text=True)
    for color in GREY, WHITE, GREY:
        if color != GREY or stage.look(MONITOR, *mark) != GREY:
            stage.do('b: blink b')
        while (line := recorder.stdout.readline()) != f'color {color}\n':
            assert line, f'the recorder ended before {color}'
        stage.still()
    recorder.kill()
    recorder.wait()
    for privacy in 'black', 'hide':
        stage.ipc('rule', '-a', 'b', f'private={privacy}')
        for by in 0, 8, 8, -16:  # also while it moves
            stage.do(f'node b -v {by} 0')
            for monitor in MONITOR, OTHER:
                _, _, pixels = stage.capture(monitor)
                assert bytes.fromhex(GREY) not in {pixels[i:i + 3] for i in range(0, len(pixels), 3)}, f'private={privacy}: {monitor} has b in a picture'
        stage.ipc('rule', '-r', 'all')
        shows(GREY, 'b is not private any more')
    stage.ipc('monitor', OTHER, '--awake', 'false')
    shows(BLACK, 'the other monitor sleeps')
    stage.ipc('monitor', OTHER, '--awake', 'true')
    shows(GREY, 'it is awake')
    if not FAKES:
        return
    # The pointer stays in the middle of a monitor: of two that are as near to the middle of the desktop, the primary one
    stage.ipc('config', 'zoom.follow', 'center')
    for primary, glass in (MONITOR, (640, 360)), (OTHER, (1920, 360)):
        stage.ipc('config', 'monitor.primary', primary)
        for x in 1500, 1600:
            stage.move(x, 300)
            stage.tap(*glass, primary)
            assert near(got := stage.reached('b'), (x - 1400, 100)), f'the middle of {primary} shows {got} of b'
    # Not on a dark one
    stage.move(1100, 300)
    shows(GREY, 'a of the first monitor, left of the pointer on the primary one')
    stage.ipc('monitor', OTHER, '--awake', 'false')
    shows(BLACK, 'beside the pointer, which is on the only monitor that is awake')
    stage.ipc('monitor', OTHER, '--awake', 'true')
    shows(GREY, 'as before')
    stage.ipc('config', 'zoom.follow', 'edge')
    stage.monitors('SIGHUP', 1)
    stage.look(MONITOR, *spot)
    stage.monitors('SIGUSR2', 2)
    for monitor in MONITOR, OTHER:
        stage.look(monitor, *spot)
    levels = [m['zoom'] for m in stage.state().monitors.values()]
    assert levels == [2, 2], f'after the other monitor was away: {levels}'
    stage.still()


with (Desk if sys.argv[1] == 'desktop' else Glass)('config{["animation.profile"] = "none", ["zoom.max"] = 8}') as stage:
    stage.open('a', 'touch')
    stage.do('node a -t floating')
    if sys.argv[1] == 'moves':  # the clock decides how long they take
        stage.alone()
        moves(stage)
    elif sys.argv[1] == 'desktop':
        desktop(stage)
    elif sys.argv[1] == 'shared':
        shared(stage)
    else:
        stage.alone()
        shapes(stage)
        if FAKES:
            view(stage)
            follows(stage)
            ends(stage)
            stage.alone(False)
            stage.ipc('config', 'zoom.max', '8')
            captures(stage)
