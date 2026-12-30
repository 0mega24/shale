#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The window border has one width on the four sides and along each corner arc, at each scale and on a turned monitor, takes the
opacity of a rule at once, and gives its room to the content when a rule takes it away. It keeps the
color of the focus when the window starts to float."""
import itertools
import math
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import pixel, share  # noqa: E402
from stage import Stage  # noqa: E402

BORDER, RADIUS = 4, 14  # with the gap of 20 the client draws the whole width of its window, with and without a border
CONFIG = f'''config{{border_width = {BORDER}, ["corner.radius"] = {RADIUS}, outer_gap = 20, borderless_monocle = false,
    gapless_monocle = false, focused_border_color = "#FF0000", unfocused_border_color = "#FF0000"}}
'''
RED, HALF, CONTENT = (255, 0, 0), (128, 0, 0), (128, 128, 128)
ROWS = [  # the steps, and the color in the middle of each edge
    ('a reload adds opacity', 'rules opacity = 0.5', HALF),
    ('a reload drops it', 'rules', RED),
    ('a command adds opacity', 'ipc rule -a * opacity=0.5', HALF),
    ('a command drops it', 'ipc rule -r all', RED),
    ('a reload takes the border', 'rules border = false', CONTENT),
    ('an equal reload', 'rules border = false', CONTENT),
    ('a window opens under it', 'a: close a; a: open a', CONTENT),
    ('a reload drops the rule', 'rules', RED),
    ('a command takes the border', 'ipc rule -a * border=off', CONTENT),
    ('monocle', 'ipc subspace -l monocle', CONTENT),
    ('a command drops the rule', 'ipc rule -r all', RED),
    ('the focused window floats', 'ipc config unfocused_border_color #00FF00; node a -t floating', RED),
]


def border_width_at(red, angle, radius, border):
    """Red coverage (0..1) summed along rays from the arc centre, averaged over 7 degrees."""
    def sample(x, y):
        i, j = math.floor(x - .5), math.floor(y - .5)
        fx, fy = x - .5 - i, y - .5 - j
        return ((red(i, j) * (1 - fx) + red(i + 1, j) * fx) * (1 - fy) +
                (red(i, j + 1) * (1 - fx) + red(i + 1, j + 1) * fx) * fy)
    rays = [math.radians(angle + d) for d in range(-3, 4)]
    steps = range(int((radius - border - 3) * 20), int((radius + 2) * 20))
    return sum(sample(radius - math.cos(a) * s / 20, radius - math.sin(a) * s / 20)
               for a in rays for s in steps) / 20 / len(rays)


def uneven_places(frame, box, scale, border):
    """Where the border of a window has another width than the one for this scale."""
    def rounded(value):
        return math.floor(value * scale + .5)
    left, top = rounded(box['x']), rounded(box['y'])
    right, bottom = rounded(box['x'] + box['width']) - 1, rounded(box['y'] + box['height']) - 1
    want, radius = rounded(border), (RADIUS + border) * scale
    middle_x, middle_y = (left + right) // 2, (top + bottom) // 2
    lines = {'left': [(left + i, middle_y) for i in range(-3, 20)], 'top': [(middle_x, top + i) for i in range(-3, 20)],
             'right': [(right - i, middle_y) for i in range(-3, 20)], 'bottom': [(middle_x, bottom - i) for i in range(-3, 20)]}
    for name, line in lines.items():
        colors = [pixel(frame, *p) for p in line]
        if colors[3:] != [RED] * want + [CONTENT] * (20 - want) or RED in colors[:3]:
            yield f'{name}: {colors.count(RED)} px, want {want}'
    corners = {'nw': (left, 1, top, 1), 'ne': (right, -1, top, 1), 'se': (right, -1, bottom, -1), 'sw': (left, 1, bottom, -1)}
    for name, (x, dx, y, dy) in corners.items():
        def red(i, j):
            red, green, _ = pixel(frame, x + dx * i, y + dy * j)  # the content is grey
            return (red - green) / 255
        for angle in range(5, 90, 10):
            width = border_width_at(red, angle, radius, want)
            if abs(width - want) > .1:
                yield f'{name} at {angle} degrees: {width:.2f} px, want {want}'


class Edges(Stage):
    border = BORDER

    def rules(self, *rule):
        (self.path/'config/shale/init.lua').write_text(CONFIG + (f'rule("*", {{{" ".join(rule)}}})' if rule else ''))
        self.signal(signal.SIGUSR1)

    def edges(self):
        """The outer pixel in the middle of each edge."""
        frame, box = self.capture('HEADLESS-1'), self.windows()['a']['box']
        x, y, right, bottom = box['x'], box['y'], box['x'] + box['width'] - 1, box['y'] + box['height'] - 1
        return [pixel(frame, *at) for at in ((x, (y + bottom) // 2), (right, (y + bottom) // 2), ((x + right) // 2, y), ((x + right) // 2, bottom))]


with Edges(CONFIG) as stage:
    stage.move(1900, 600)
    stage.ipc('monitor', '-f', 'HEADLESS-1')
    stage.open('a')
    stage.until(lambda: stage.edges() == [RED] * 4, lambda: f'the window, {stage.edges()}')
    wrong = []
    turned = '90', '180', '270', 'flipped', 'flipped-90', 'flipped-180', 'flipped-270'
    for turn, scale, border in share([*itertools.product(['normal'], (1, 1.25, 1.5, 1.75, 2), (1, 2, 3, 5)), *itertools.product(turned, (1, 1.5), [3])]):
        # Whole logical pixels at each scale, so grim resizes nothing. The client draws a width in steps of 8: the gap lets it fill its place.
        stage.border, gap = border, next(gap for gap in range(21, 25) if ((840 if '90' in turn or '270' in turn else 1260) / scale - 2 * gap - 2 * border) % 8 == 0)
        stage.ipc('monitor', 'HEADLESS-1', '--mode', '1260x840', '--transform', turn, '--scale', scale)
        stage.ipc('config', 'outer_gap', gap)
        stage.ipc('config', 'border_width', border)
        stage.rest()
        for _ in range(20):  # each picture is a frame, and the first one can be too early
            uneven = list(uneven_places(stage.capture('HEADLESS-1'), stage.windows()['a']['box'], scale, border))
            if not uneven:
                break
        else:
            wrong.append(f'{turn}, scale {scale}, border {border}: ' + '; '.join(uneven[:6]))
    stage.do(f'ipc monitor HEADLESS-1 --mode 1280x720 --transform normal --scale 1; ipc config outer_gap 20; ipc config border_width {BORDER}')
    stage.border = BORDER
    stage.rest()
    for what, steps, want in ROWS if share([False, True])[-1] else []:  # each row goes on from the one before
        stage.do(steps)
        for _ in range(20):  # each picture is a frame, and the first one can be too early
            got = stage.edges()
            if all(abs(a - b) <= 2 for edge in got for a, b in zip(edge, want)):
                break
        else:
            wrong.append(f'{what}: the edges are {got}, not {want}')
    assert not wrong, '\n'.join(wrong)
