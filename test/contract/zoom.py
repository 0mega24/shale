#!/usr/bin/env python3
"""The zoom of a monitor: a finger and the pointer reach what the picture shows under them, the view follows the pointer,
and the lock ends it (shale-t26a.16)."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed  # noqa: E402
from stage import FAKES, Stage  # noqa: E402

BLACK, GREY = '000000', '808080'
MONITOR, OTHER = 'HEADLESS-1', 'HEADLESS-2'
SHAPES = ((1, 'normal'), (1.5, 'normal'), (1, '90'), (1.5, '270'), (1.25, '180'))


class Glass(Stage):
    def zoom(self, level, monitor=MONITOR):
        self.ipc('monitor', monitor, '--zoom', str(level))

    def tap(self, x, y, monitor=MONITOR):
        """A finger on a pixel of the glass, given in the layout as if nothing was larger."""
        found = next(m for m in self.query('-M', '--json') if m['connector'] == monitor)
        width, height = (round(found['rectangle'][k] * found['scale']) for k in ('width', 'height'))
        if found['transform'] in ('90', '270'):
            width, height = height, width
        px, py, *_ = self.in_buffer(monitor, x, y, 0, 0)
        self.fake('panel', monitor)
        self.fake('touch down', 1, (px + (.5 if px < width else -.5)) / width, (py + (.5 if py < height else -.5)) / height)
        self.fake('touch up', 1)

    def reached(self, name):
        """Where the last finger reached the window, or None."""
        self.settle()
        downs = [event.split() for event in self.named[name].events if event.startswith('down')]
        self.forget()
        return (float(downs[-1][-2]), float(downs[-1][-1])) if downs else None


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


with Glass('config{["animation.profile"] = "none", ["zoom.max"] = 8}') as stage:
    shapes(stage)
    if FAKES:
        view(stage)
        ends(stage)
