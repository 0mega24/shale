#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The four corners of a window are mirror images wherever they are on the monitor: border, content
and shadow, also on a GPU that has the position of a pixel in 16 bits (support/half_position.c)."""
import itertools
import math
import os
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Session, pixel  # noqa: E402

CONFIG = '''config{borderless_monocle = false, gapless_monocle = false, focused_border_color = "#FF0000",
    ["shadow.enabled"] = true, ["shadow.blur_sigma"] = 8, ["shadow.color"] = "#00FF00"}
'''
# The monitor size is even, or the software renderer crashes (docs/known-issues.md): underscan makes
# the window odd.
SCREENS = ('1920x1080', 1), ('2304x2160', 1), ('1920x1080', 1.5)
SHAPES = (28, 6), (14, 2), (9, 4)
OUTSIDE = 8  # px of shadow around the border that count too
CONTENT = (128, 128, 128)


def corner_difference(frame, box, reach):
    """The largest difference of a color between the top left corner and the others, for each of them."""
    left, top, right, bottom = box
    corners = {'nw': (left, 1, top, 1), 'ne': (right - 1, -1, top, 1),
               'sw': (left, 1, bottom - 1, -1), 'se': (right - 1, -1, bottom - 1, -1)}
    def colors(name):
        x, dx, y, dy = corners[name]
        return [c for j in range(-OUTSIDE, reach) for i in range(-OUTSIDE, reach)
                for c in pixel(frame, x + dx * i, y + dy * j)]
    want = colors('nw')
    seen = set(zip(want[0::3], want[1::3], want[2::3]))
    assert {(255, 0, 0), CONTENT} <= seen and any(g > r for r, g, _ in seen), 'no border, content or shadow'
    return {name: max(abs(a - b) for a, b in zip(want, colors(name))) for name in ('ne', 'sw', 'se')}


with Session(CONFIG, LD_PRELOAD=os.environ['HALF_POSITION_SO']) as session:
    session.client()('open', 'a')
    failures = []
    for (mode, scale), odd, (radius, border) in itertools.product(SCREENS, (0, 1), SHAPES):
        session.ipc('monitor', 'HEADLESS-1', '--mode', mode, '--scale', scale)
        session.ipc('config', 'underscan.bottom', odd)
        session.ipc('config', 'corner.radius', radius)
        session.ipc('config', 'border_width', border)
        session.ipc('config', 'window_gap', 24 - border)  # the client draws a width in steps of 8, so it fills its place
        end, last = time.monotonic() + HANG, 'no border'
        while True:
            window, = session.state().listed()
            box = window['box']
            size = session.root(window['id'])['content_size']
            if size == {'width': box['width'] - 2 * border, 'height': box['height'] - 2 * border}:
                break
            assert time.monotonic() < end, f'the client draws {size} in {box}'
        edges = [math.floor(v * scale + .5) for v in (box['x'], box['y'], box['x'] + box['width'], box['y'] + box['height'])]
        for _ in range(20):  # each picture is a frame, and the first ones can be too early
            frame = session.capture()
            assert '{}x{}'.format(*frame[:2]) == mode
            if pixel(frame, edges[0], edges[1] + 99) == (255, 0, 0):
                last = corner_difference(frame, edges, round((radius + border) * scale) + 2)
                if max(last.values()) <= 2:
                    break
        else:
            failures.append(f'{mode} scale {scale} odd {odd} radius {radius} border {border}: {last}')
    assert not failures, 'difference to the top left corner, of 255:\n' + '\n'.join(failures)
