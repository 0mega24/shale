#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The tilt of a monitor: the glass shows the picture turned, a finger and a pen reach what is under them there, and each
picture of the monitor is straight (shale-ihjz.5)."""
import math
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed  # noqa: E402
from stage import FAKES, Stage  # noqa: E402

BLACK, GREY, WHITE, LOCK = '000000', '808080', 'ffffff', '404040'
MONITOR, OTHER = 'HEADLESS-1', 'HEADLESS-2'
SHAPES = ((1, 'normal'), (1.5, 'normal'), (1, '90'), (1.25, '180'), (1.5, '270'), (1, 'flipped-90'))
CONFIG = '''config{["animation.profile"] = "none", ["zoom.max"] = 8, ["input.tablet_output"] = "HEADLESS-1"}
rule("a", {state = "floating", size = "160x96"}) rule("secret", {state = "floating", size = "160x96", capture = false})
config_for("unknown:unknown:HEADLESS-3", "tilt", 5)
'''


class Glass(Stage):
    def tilt(self, degrees):
        self.degrees = float(degrees)
        self.ipc('config', '-m', MONITOR, 'tilt', str(degrees))

    def on_glass(self, x, y):
        """Where the glass shows a point of the layout: turned clockwise around the middle."""
        width, height = self.size()
        angle, x, y = math.radians(self.degrees), x - width / 2, y - height / 2
        return (width / 2 + x * math.cos(angle) - y * math.sin(angle), height / 2 + x * math.sin(angle) + y * math.cos(angle))

    def size(self):
        box = next(m for m in self.state().monitors.values() if m['connector'] == MONITOR)['box']
        return box['width'], box['height']

    def see(self, what, x, y, color, monitor=MONITOR):
        """The color of the glass at a place of it."""
        area = self.in_buffer(MONITOR, x - 1, y - 1, 2, 2)  # a mirror here is as large
        self.until(lambda: self.shown(monitor, *area) == color, lambda: f'{what}: {self.shown(monitor, *area)}, not {color}')

    def put(self, name, x, y):
        now = self.at(name, 0, 0)
        self.do(f'node {name} -v {round(x - now[0])} {round(y - now[1])}; rest')


def near(got, want, by=1.2):
    return got is not None and all(abs(g - w) <= by for g, w in zip(got, want))


def corners(stage):
    """The window near each corner of the monitor: what the glass shows at its corner and beside it, and what a finger
    there reaches. The window moves while the tilt stays, so this is also the test of the damage."""
    for scale, transform in SHAPES:
        stage.tilt(0)
        stage.ipc('monitor', MONITOR, '--scale', str(scale), '--transform', transform)
        stage.measure()
        width, height = stage.size()
        for degrees in (0, 1, -2.5, 5):
            stage.tilt(degrees)
            for right in (0, 1):
                for bottom in (0, 1):
                    stage.put('a', (width - 160 - width * .1) if right else width * .1, (height - 96 - height * .1) if bottom else height * .1)
                    left, top = stage.at('a', 0, 0)
                    edge = 160 * right, 96 * bottom
                    for dx, dy in ((5, 5), (-5, 5), (5, -5), (40, -5)):  # from the corner to the inside
                        inside = dx > 0 and dy > 0
                        at = edge[0] + (-dx if right else dx), edge[1] + (-dy if bottom else dy)
                        glass = stage.on_glass(left + at[0], top + at[1])
                        what = f'{degrees} degrees, scale {scale}, {transform}, {at} in the window'
                        stage.see(what, *glass, GREY if inside else BLACK)
                        stage.tap(*glass)
                        got = stage.reached('a')
                        assert near(got, at) if inside else got is None, f'{what}: the finger reached {got}'
    stage.tilt(0)
    stage.ipc('monitor', MONITOR, '--scale', '1', '--transform', 'normal')
    stage.measure()


def straight(stage):
    """A picture of the monitor and a mirror show the window where it is, with the zoom too, and a private one is black."""
    stage.ipc('monitor', OTHER, '--mirror', MONITOR)
    stage.measure()
    stage.move(640, 600)
    stage.open('secret')
    stage.put('secret', 900, 100)
    stage.put('a', 100, 100)
    for degrees in (0, 5):
        stage.tilt(degrees)
        for x, y, color in ((104, 104, GREY), (254, 104, GREY), (104, 190, GREY), (254, 190, GREY), (95, 104, BLACK), (104, 95, BLACK)):
            what = f'{degrees} degrees, {x}, {y}'
            stage.see(f'the glass at {what}', *stage.on_glass(x + 1, y + 1), color)
            stage.see(f'the mirror at {what}', x + 1, y + 1, color, OTHER)
            assert (got := stage.look(MONITOR, x, y, 2, 2)) == color, f'the picture at {what}: {got}, not {color}'
        stage.see(f'the private window at {degrees}', *stage.on_glass(980, 150), GREY)
        assert (got := stage.look(MONITOR, 904, 104, 150, 86)) == BLACK, f'the private window in a picture: {got}'
    stage.do('a: blink a')
    stage.see('a new frame of the window', *stage.on_glass(144, 148), WHITE)  # 8x16 pixels of it
    assert stage.look(MONITOR, 140, 140, 8, 16) == WHITE
    stage.do('a: blink a')
    # The zoom comes first: the glass turns the larger picture, and the others get that one as it is
    stage.move(0, 0)
    stage.ipc('monitor', MONITOR, '--zoom', '2')
    stage.tap(*stage.on_glass(196, 220))
    assert (got := stage.reached('a')) is None, f'the edge of the larger window: {got}'
    stage.tap(*stage.on_glass(220, 240))
    assert near(got := stage.reached('a'), (10, 20)), f'a finger with the zoom reached {got}'
    for x, y, color in ((210, 210, GREY), (505, 210, GREY), (210, 380, GREY), (190, 210, BLACK), (530, 210, BLACK)):
        stage.see(f'the glass at {x}, {y} with the zoom', *stage.on_glass(x, y), color)
        stage.see(f'the mirror at {x}, {y} with the zoom', x, y, color, OTHER)
        assert (got := stage.look(MONITOR, x - 1, y - 1, 2, 2)) == color, f'the picture at {x}, {y} with the zoom: {got}, not {color}'
    stage.ipc('monitor', MONITOR, '--zoom', 'off')
    stage.see('the glass without the zoom', *stage.on_glass(110, 110), GREY)
    stage.see('the glass without the zoom', *stage.on_glass(300, 300), BLACK)
    stage.ipc('monitor', OTHER, '--mirror', 'off')
    stage.do('secret: close secret')


def pointers(stage):
    """The cursor is in the picture, at the place that it points at. A pen reaches what is under it."""
    stage.put('a', 100, 100)
    stage.move(180, 110)
    places = {0: (184, 118)}
    stage.tilt(5)
    places[5] = stage.on_glass(*places[0])
    for degrees in (0, 5, 0):
        stage.tilt(degrees)
        for place, (x, y) in places.items():
            area = round(x) - 4, round(y) - 6, 12, 12
            stage.until(lambda: (stage.shown(MONITOR, *area) != 'mixed') == (place != degrees),
                        lambda: f'{degrees} degrees, where the cursor is at {place}: {stage.shown(MONITOR, *area)}')
    stage.forget()
    for degrees in (0, 5, -2.5):
        stage.tilt(degrees)
        for x, y in ((3, 3), (157, 3), (3, 93), (157, 93)):
            glass = stage.on_glass(*stage.at('a', x, y))
            stage.forget()
            stage.fake('pen in', glass[0] / 1280, glass[1] / 720)
            stage.settle()
            moves = [event.split() for event in stage.named['a'].events if event.startswith('pen-motion')]
            got = tuple(map(float, moves[-1][-2:])) if moves else None
            assert near(got, (x, y)), f'{degrees} degrees: the pen over {x}, {y} reached {got}'
            stage.fake('pen out', 0, 0)
    stage.move(640, 600)


def edges(stage):
    """What the turn takes from the glass, what underscan does about it, and that the lock keeps the tilt."""
    stage.tilt(5)
    stage.do('node a -t fullscreen; rest')
    stage.see('the middle', 640, 360, GREY)
    for x, y in ((3, 3), (1276, 716)):  # the picture ends there, and at the other two corners it goes over the glass
        stage.see('a black corner', x, 716 - y + 3 if y == 3 else 3, BLACK)
        stage.tap(x, 716 if y == 3 else 3)
        assert (got := stage.reached('a')) is None, f'a finger in a black corner reached {got}'
    for side, size in (('left', 40), ('top', 70), ('right', 40), ('bottom', 70)):
        stage.ipc('config', '-m', MONITOR, f'underscan.{side}', str(size))
    stage.do('rest')
    box = stage.windows()['a']['box']
    assert (box['x'], box['y'], box['width'], box['height']) == (40, 70, 1200, 580), box
    for x, y in ((3, 3), (1197, 3), (3, 577), (1197, 577)):
        glass = stage.on_glass(40 + x, 70 + y)
        stage.see(f'the corner {x}, {y} with underscan', *glass, GREY)
        stage.tap(*glass)
        assert near(got := stage.reached('a'), (x, y)), f'with underscan {x}, {y}: {got}'
    locker = stage.client()
    locker('lock')
    stage.wait(lambda: locker.take('locked'), 'the lock')
    stage.see('the lock', 640, 360, LOCK)
    stage.see('a black corner of the lock', 3, 716, BLACK)
    locker('unlock')
    locker.kill()
    stage.see('after the lock', 640, 360, GREY)
    stage.ipc('monitor', MONITOR, '--enabled', 'false')
    stage.ipc('monitor', MONITOR, '--enabled', 'true', '--pos', '-1280,0')
    stage.do('rest')
    stage.see('a black corner after the monitor was off', -1277, 716, BLACK)
    stage.ipc('monitor', MONITOR, '--mirror', OTHER)
    stage.ipc('config', 'tilt', '0')  # is read for each monitor, and a mirror is none
    stage.ipc('monitor', MONITOR, '--mirror', 'off')
    stage.do('rest')
    left = next(m for m in stage.state().monitors.values() if m['connector'] == MONITOR)['box']['x']
    stage.see('the window after it was a mirror', left + 640, 360, GREY)
    stage.see('a black corner after it was a mirror', left + 3, 716, BLACK)


def settings(stage):
    for wrong in ('5.1', '-6', 'x', 'nan', '1x'):
        try:
            stage.ipc('config', '-m', MONITOR, 'tilt', wrong)
        except Failed:
            continue
        raise AssertionError(f'tilt {wrong!r} is taken')
    stage.ipc('config', '-m', MONITOR, 'tilt', '-0.1')
    assert stage.ipc('config', '-m', MONITOR, 'tilt').strip() == '-0.1'
    assert stage.ipc('config', 'tilt').strip() == '0', 'the other monitor stays straight'
    if FAKES:
        stage.signal(signal.SIGUSR2)
        stage.until(lambda: any(m['connector'] == 'HEADLESS-3' for m in stage.state().monitors.values()), 'the third monitor')
        new = next(m for m in stage.state().monitors.values() if m['connector'] == 'HEADLESS-3')
        stage.ipc('monitor', 'HEADLESS-3', '-f')
        stage.start('back')('layer', 'back', 'background', '0')
        for what, x, y, color in (('the middle', 640, 360, GREY), ('a corner', 3, 716, BLACK)):
            area = stage.in_buffer('HEADLESS-3', new['box']['x'] + x - 1, new['box']['y'] + y - 1, 2, 2)
            stage.until(lambda area=area, color=color: stage.shown('HEADLESS-3', *area) == color, f'{what} of a new monitor with a tilt to be {color}')


stage = Glass(CONFIG)
stage.watch_glass()
with stage:
    if FAKES:
        stage.open('a', 'touch', 'pen')
        {'corners': corners, 'straight': straight, 'pointers': pointers, 'edges': edges, 'settings': settings}[sys.argv[1]](stage)
    else:  # the release build tells nothing about the glass
        settings(stage)
        stage.open('a')
        stage.move(640, 600)  # the cursor is part of the picture
        stage.put('a', 100, 100)
        stage.ipc('config', '-m', MONITOR, 'tilt', '5')
        stage.until(lambda: stage.look(MONITOR, 104, 104, 150, 86) == GREY, 'the straight window in a picture')
