#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The layout canvas: the windows of a subspace lie on a plane without an end, and it shows a part of it.

canvas.py commands|pointer|swipe|overview|x11|edges|leaves"""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scroll_layout  # noqa: E402
from scroll_layout import LEFT, RIGHT, Row, pictures  # noqa: E402
from session import changed, pixels_of  # noqa: E402

CONFIG = scroll_layout.CONFIG.replace('"columns"', '"canvas"')
# `plane` has the windows from the left, each with its x, y, width and height; one in brackets is out of view. The monitor is
# 1280x720, and a new window is half as wide and as high as it.
THREE = 'open a; open b; open c; plane (a -640 0 640 720), b 0 0 640 720, c 640 0 640 720'
SMALL = 'ipc config canvas.height 0.5; open a; open b; plane a 0 0 640 360, b 640 0 640 360'
FREE = 'ipc config canvas.free_placement true'
COMMANDS = [
    ('a window moves by pixels, up to the next one', f'{FREE}; ipc config canvas.width 0.25; ipc config canvas.height 0.5; open a; open b; node b -v 37 10; '
     'plane a 0 0 320 360, b 357 10 320 360; node b -v -50 0; plane a 0 0 320 360, b 320 10 320 360; fails node b -v -50 0; focus b'),
    ('and gets a box', f'{FREE}; {SMALL}; node b --place 100,400,300x200; plane a 0 0 640 360, b 100 400 300 200; node b --place -20,-10,25%x50%; '
     'plane a 0 0 640 360, b 940 350 320 360; fails node b --place -20,-10,25%x50%'),
    ('an occupied one gives the nearest free place', f'{FREE}; {SMALL}; node b --place 400,300,300x200; plane a 0 0 640 360, b 400 360 300 200'),
    ('only with the setting', f'{SMALL}; fails node b -v 1 1; fails node b --place 0,0,9x9; '
     f'{FREE}; node b -v 1 1; ipc subspace -l tree; fails node b -v 1 1'),
    ('with gaps the box is the one of the window', f'ipc config outer_gap 20; ipc config inner_gap 10; {FREE}; open a; open b; node b --place 700,33,301x203; box b 700 33 301 203; '
     'node b -v 7 5; box b 707 38 301 203'),
    ('such a place stays', f'{FREE}; {SMALL}; node b --place 333,417,299x187; plane a 0 0 640 360, b 333 417 299 187; ipc subspace -l tree; layout tree; ipc subspace -l canvas; '
     'plane a 0 0 640 360, b 333 417 299 187; ipc monitor HEADLESS-1 --scale 1.5; is_ b visible True; ipc monitor HEADLESS-1 --scale 1; plane a 0 0 640 360, b 333 417 299 187; '
     'ipc config canvas.free_placement false; node a -f; node b -f; plane a 0 0 640 360, b 333 417 299 187; monitors SIGHUP 1; monitors SIGUSR2 2; ipc subspace -f one; '
     'plane a 0 0 640 360, b 333 417 299 187'),
    ('a new window is beside the focus', f'open a; plane a 0 0 640 720; open b; plane a 0 0 640 720, b 640 0 640 720; open c; '
     'plane (a -640 0 640 720), b 0 0 640 720, c 640 0 640 720; node a -f; plane a 0 0 640 720, b 640 0 640 720, (c 1280 0 640 720)'),
    ('a free side in view comes first', f'{SMALL}; open c; plane a 0 0 640 360, b 640 0 640 360, c 640 360 640 360; open d; '
     'plane a 0 0 640 360, d 0 360 640 360, b 640 0 640 360, c 640 360 640 360'),
    ('the size of a new window', 'ipc config canvas.width 0.25; ipc config canvas.height 0.75; open a; plane a 0 0 320 540'),
    ('a window moves to the next free place', f'{THREE}; node a -f; node a -v east; plane (b -640 0 640 720), c 0 0 640 720, a 640 0 640 720'),
    ('also where no other window is', 'open a; open b; node b -v south; plane (a 0 -720 640 720), b 640 0 640 720'),
    ('the focus goes to what lies there, in view or not', f'{THREE}; node -f west; focus b; node -f west; focus a; '
     'plane a 0 0 640 720, b 640 0 640 720, (c 1280 0 640 720); node -f east; node -f east; focus c'),
    ('up and down too', f'{SMALL}; open c; open d; node d -v south; node d -v south; node b -f; node -f south; focus c; node -f west; focus a; node -f south; focus d'),
    ('a close leaves a hole, and the next window takes it', f'{THREE}; node b -f; close b; focus c; plane (a -640 0 640 720), c 640 0 640 720; '
     'open d; plane (a -640 0 640 720), d 0 0 640 720, c 640 0 640 720'),
    ('two windows change places', f'{THREE}; node c -s b; plane (a -640 0 640 720), c 0 0 640 720, b 640 0 640 720'),
    ('a window goes beside another one', 'open a; open b; open c; node c -D a south; plane (a 0 -720 640 720), c 0 0 640 720, (b 640 -720 640 720)'),
    ('a larger window pushes the others', 'open a; open b; node a -f; node a -z right 100 0; plane a 0 0 740 720, b 740 0 640 720; '
     'node a -z right -200 0; plane a 0 0 540 720, b 740 0 640 720; node a -z bottom 0 -120; plane a 0 0 540 600, b 740 0 640 720'),
    ('also to the left and up', f'{SMALL}; node b -z west -100 0; plane a -100 0 640 360, b 540 0 740 360; node b -v south; node b -z north 0 -60; heights a 360, b 420'),
    ('the width of a window', 'open a; open b; node a -f; node a -r 0.25; plane a 0 0 320 720, b 640 0 640 720; node a -r next; '
     'plane a 0 0 427 720, b 640 0 640 720; node a -r 0.6; plane a 0 0 768 720, b 768 0 640 720'),
    ('the view goes anywhere and stays there', f'{THREE}; ipc subspace -v -0.25 0.5; plane a -320 -360 640 720, b 320 -360 640 720, c 960 -360 640 720; '
     'focus c; node focused -f; plane (a -640 0 640 720), b 0 0 640 720, c 640 0 640 720'),
    ('the window in the middle gets the focus', f'{THREE}; ipc subspace -v -0.55 0; plane a 64 0 640 720, b 704 0 640 720, (c 1344 0 640 720); focus a'),
    ('or none, when none is in view', 'open a; open b; node b -v south; node b -v south; node b -v south; node a -f; ipc subspace -v 0 1; focus None; '
     'ipc subspace -v 0 -0.5; focus a'),
    ('the view stops at the last window', 'open a; ipc subspace -v 40 40; plane a -576 -684 640 720; fails subspace -v 1 1; ipc subspace -v -40 0; plane a 1216 -684 640 720'),
    ('only a canvas has a view to move', 'ipc subspace -l tree; open a; fails subspace -v 1 1; ipc subspace -l columns; fails subspace -v 1 1; '
     'ipc subspace -l canvas; ipc subspace -v 0.1 0; plane a -128 0 640 720'),
    ('the gaps', 'ipc config outer_gap 20; ipc config inner_gap 10; open a; open b; open c; plane (a -605 20 615 680), b 20 20 615 680, c 645 20 615 680'),
    ('a whole view further the gaps are the same', 'ipc config outer_gap 20; ipc config inner_gap 10; open a; open b; open c; open d; node a -f; ipc subspace -v 1 0; '
     'plane (a -1230 20 615 680), (b -605 20 615 680), c 20 20 615 680, d 645 20 615 680'),
    ('fullscreen and back', f'{THREE}; ipc subspace -v 0 0.25; node c -t fullscreen; box c 0 0 1280 720; fails subspace -v 0 0.1; node c -t tiled; '
     'plane (a -640 -180 640 720), b 0 -180 640 720, c 640 -180 640 720'),
    ('a floating window leaves a hole and comes back to it', f'{THREE}; node b -t floating; plane (a -640 0 640 720), c 640 0 640 720; node b -t tiled; '
     'plane (a -640 0 640 720), b 0 0 640 720, c 640 0 640 720'),
    ('a hidden window keeps its place', f'{THREE}; node b -g minimized=on; is_ b visible False; node b -g minimized=off; plane (a -640 0 640 720), b 0 0 640 720, c 640 0 640 720'),
    ('to another workspace and back', f'{THREE}; node c -w two; ipc subspace -f two; plane c 0 0 640 720; node c -w one; ipc subspace -f one; node b -f; '
     'node c -f; plane (a -640 0 640 720), b 0 0 640 720, c 640 0 640 720'),
    ('a change of the layout loses nothing', f'{THREE}; node c -v south; node c -r 0.4; ipc subspace -l tree; layout tree; box a 0 0 640 720; '
     'ipc subspace -l canvas; layout canvas; plane (a -640 -720 640 720), (b 0 -720 640 720), c 640 0 512 720; ipc subspace -l next; layout monocle; ipc subspace -l next; '
     'layout canvas; ipc config layout.default tree; layout tree; ipc config layout.default canvas; plane (a -640 -720 640 720), (b 0 -720 640 720), c 640 0 512 720'),
    ('a move stays on the canvas, and -m goes to the next monitor', 'open a; node a -v east; plane a 640 0 640 720; node a -v east; plane a 640 0 640 720; node a -m HEADLESS-2; ipc monitor -f HEADLESS-2; '
     'plane a 1280 0 640 720; ipc monitor -f HEADLESS-1; open b; plane b 0 0 640 720'),
    ('the focus goes on to the next monitor', 'ipc config navigation.cross_monitor true; ipc subspace -f side; open d; ipc subspace -f one; open a; open b; '
     'node -f east; focus d; node -f west; focus b; ipc config navigation.cross_monitor false'),
    ('the monitor goes and comes back', f'ipc subspace -f side; {THREE.split("; plane")[0]}; ipc subspace -v -0.25 0.25; monitors SIGHUP 1; monitors SIGUSR2 2; '
     'ipc subspace -f side; plane a 960 -180 640 720, b 1600 -180 640 720, c 2240 -180 640 720'),
    ('a resize on the other monitor leaves the view, and the focus brings its window in', f'ipc subspace -f side; open d; ipc subspace -f one; {THREE}; '
     'ipc subspace -v -0.25 0.25; node d -z right -100 0; plane a -320 -180 640 720, b 320 -180 640 720, c 960 -180 640 720; node c -f; '
     'plane (a -640 0 640 720), b 0 0 640 720, c 640 0 640 720'),
    ('a move with two keys', f'{THREE}; node a -f; node a --pick-place east; key 36; plane (b 640 -720 640 720), a 640 0 640 720, (c 1280 -720 640 720)'),
    ('a window comes back while it still moves out of view', f'{THREE}; node b -v south; ipc config animation.profile slow; node a -f; node b -f; focus b; '
     'is_ b visible True; node a -f; ipc config animation.profile none; still; plane a 0 0 640 720, (b 640 720 640 720), (c 1280 0 640 720)'),
]
GRAB = 'ipc config pointer.right_drag resize_side; hand: modifiers 64'
LOOSE = 'hand: modifiers 0'
POINTER = [
    ('a drag goes to the nearest free place', f'{SMALL}; {GRAB}; move 960 180; press; move 300 500; color 100 600 204545; '
     f'color 700 100 808080; release; {LOOSE}; plane a 0 0 640 360, b 0 360 640 360; focus b; color 100 600 808080'),
    ('or stays', f'{SMALL}; {GRAB}; move 960 180; press; move 1000 200; release; {LOOSE}; plane a 0 0 640 360, b 640 0 640 360'),
    ('beside a window, with one edge on a line', f'{SMALL}; node b -r 0.25; open c; node c -v south; node a -f; plane a 0 0 640 360, b 640 0 320 360, (c 640 720 640 360); {GRAB}; '
     f'move 800 180; press; move 500 560; release; {LOOSE}; plane a 0 0 640 360, b 320 360 320 360, (c 640 720 640 360)'),
    ('the view goes along at the edge', f'open a; open b; {GRAB}; move 960 300; press; move 960 717; above a -420; move 960 690; release; {LOOSE}; '
     'plane (a 0 -720 640 720), b 0 0 640 720; focus b'),
    ('not in the middle', f'open a; open b; {GRAB}; move 960 300; press; move 960 640; sleep .3; plane a 0 0 640 720, b 640 0 640 720; move 960 300; release; {LOOSE}'),
    ('from a tiled subspace', f'ipc subspace -f side; ipc subspace -l tree; open n; ipc subspace -f one; {SMALL}; {GRAB}; move 1900 300; press; move 300 500; release; {LOOSE}; '
     'focus n; plane a 0 0 640 360, n 0 360 640 360, b 640 0 640 360'),
    ('to a tiled subspace on the next monitor', f'ipc subspace -f side; ipc subspace -l tree; open n; ipc subspace -f one; {SMALL}; {GRAB}; move 960 180; press; '
     f'move 1300 300; release; {LOOSE}; focus b; box b 1280 0 640 720; ipc subspace -f one; plane a 0 0 640 360'),
    ('to a canvas on the next monitor', f'ipc subspace -f side; open n; ipc subspace -f one; open a; open b; {GRAB}; move 960 300; press; move 2200 300; release; {LOOSE}; '
     'focus b; plane n 1280 0 640 720, b 1920 0 640 720'),
    ('to an empty one', f'open a; open b; {GRAB}; move 960 300; press; move 2200 300; release; {LOOSE}; focus b; plane b 1280 0 640 720'),
    ('with free placement a window stays where it is let go, and so does the view', f'{FREE}; {SMALL}; {GRAB}; move 960 180; press; move 980 560; color 1200 500 204545; '
     f'color 640 500 000000; release; {LOOSE}; plane a 0 0 640 360, b 660 380 640 360; focus b'),
    ('near an edge it goes there', f'{FREE}; {SMALL}; {GRAB}; move 960 180; press; move 325 545; release; {LOOSE}; plane a 0 0 640 360, b 0 360 640 360'),
    ('what is taken gives the nearest free place', f'{FREE}; {SMALL}; {GRAB}; move 960 180; press; move 500 400; release; {LOOSE}; plane a 0 0 640 360, b 180 360 640 360'),
    ('with gaps too', f'ipc config outer_gap 20; ipc config inner_gap 10; {FREE}; ipc config canvas.width 0.3; ipc config canvas.height 0.3; open a; open b; {GRAB}; move 600 100; '
     f'press; move 677 351; release; {LOOSE}; box b 472 271 365 197'),
    ('to any place of a canvas on the next monitor', f'ipc subspace -f side; {FREE}; ipc subspace -f one; {SMALL}; {GRAB}; move 960 180; press; move 1700 400; release; {LOOSE}; '
     'focus b; box b 1380 220 640 360'),
    ('a drag of a side', f'open a; open b; {GRAB}; move 660 300; press 273; move 560 300; plane a -100 0 640 720, b 540 0 740 720; move 610 300; release 273; {LOOSE}; '
     'plane a -100 0 640 720, b 590 0 690 720'),
    ('a drag of a corner', f'{SMALL}; {GRAB}; ipc config pointer.right_drag resize_corner; move 600 340; press 273; move 700 440; release 273; {LOOSE}; '
     'plane a 0 0 740 460, b 740 0 640 360'),
    ('a hover gives the focus and moves nothing', f'{THREE}; ipc subspace -v -0.25 0; ipc config focus_follows_pointer true; move 640 300; move 100 300; focus a; '
     'plane a -320 0 640 720, b 320 0 640 720, c 960 0 640 720; press; release; plane a 0 0 640 720, b 640 0 640 720, (c 1280 0 640 720)'),
]
# `pan`: the fingers are so far to the right and down since the start, at that time in ms.
SWIPE = [
    ('the view goes with the fingers, on both axes', f'{THREE}; begin; pan 200 100 300; pan 300 150 900; color 100 300 808080; corner 300 300; plane (a -640 0 640 720), b 0 0 640 720, c 640 0 640 720; '
     'fake swipe end 1200; plane a -340 150 640 720, b 300 150 640 720, c 940 150 640 720; focus c; corner 300 300'),
    ('it stays where the fingers let go', f'{THREE}; begin; pan 40 0 20; pan 90 10 40; fake swipe end 45; plane a -550 10 640 720, b 90 10 640 720, c 730 10 640 720'),
    ('up and down alone', f'{THREE}; begin; pan 0 -200 300; fake swipe end 900; plane (a -640 -200 640 720), b 0 -200 640 720, c 640 -200 640 720'),
    ('the window in the middle gets the focus', f'{THREE}; begin; pan 700 0 900; fake swipe end 1200; focus a; plane a 60 0 640 720, b 700 0 640 720, (c 1340 0 640 720)'),
    ('not farther than the last window', f'{THREE}; begin; pan 0 5000 900; corner 300 684; pan 0 4900 1000; corner 300 584; fake swipe end 1200; plane (a -640 584 640 720), b 0 584 640 720, c 640 584 640 720'),
    ('an empty canvas moves the workspace', 'begin; pan -900 0 900; fake swipe end 1200; on two'),
    ('and one below a fullscreen window', f'{THREE}; node c -t fullscreen; begin; pan -900 0 900; fake swipe end 1200; on two'),
    ('a floating window stays', f'{THREE}; open f fixed; begin; pan 300 100 900; box f 534 279 212 162; fake swipe end 1200; box f 534 279 212 162; '
     'plane a -340 100 640 720, b 300 100 640 720, c 940 100 640 720'),
    ('a window opens', f'{THREE}; node b -f; begin; pan 300 0 900; open d; fake swipe end 1200; focus d'),
    ('all windows close', f'{THREE}; begin; pan 300 0 900; close a; close b; close c; pan 310 0 1000; fake swipe end 1200; on one'),
    ('another layout', f'{THREE}; begin; pan 300 0 900; ipc subspace -l tree; pan 310 0 1000; fake swipe end 1200; layout tree; box a 0 0 640 720; corner 0 300'),
    ('the overview', f'{THREE}; begin; pan 300 0 900; ipc overview open; fake swipe end 1200; ipc overview close; still; plane (a -640 0 640 720), b 0 0 640 720, c 640 0 640 720; corner 640 0'),
    ('on the second monitor', f'ipc subspace -f side; {THREE.split("; plane")[0]}; begin; pan 300 100 900; fake swipe end 1200; '
     'plane a 940 100 640 720, b 1580 100 640 720, c 2220 100 640 720'),
]
# `small`: as in scroll_layout.py.
OVERVIEW = [
    ('a small workspace shows the whole plane', f'{THREE}; node c -v south; ipc overview open; small a 125 0 250, b 375 0 250, c 625 500 250; ipc overview close; '
     'plane (a -640 -720 640 720), (b 0 -720 640 720), c 640 0 640 720'),
    ('one that is not larger is as it is', 'open a; ipc overview open; small a 0 0 500; ipc overview close'),
    ('a click on a window out of view', f'{THREE}; ipc overview open; settle; still; click a; focus a; plane a 0 0 640 720, b 640 0 640 720, (c 1280 0 640 720)'),
]
# With X11 windows. X has no edges, so p lies over q below its own monitor.
X11 = [
    ('a click goes to the window that shows', 'ipc subspace -f side; x: open z; ipc subspace -f one; x: open a; x: open p; node p -v south; node a -f; x: open q; node q -v east; '
     'ipc subspace -v 0.25 0.5; move 100 500; press; release; gets p; node q -f; ipc subspace -v 0.25 0.5; move 600 100; press; release; gets q; node a -f; '
     'ipc subspace -v 0.25 0; move 1000 100; press; release; gets q; node a -f; ipc subspace -v 0.25 0; move 1300 100; press; release; gets z; '
     'move 100 100; press; release; gets a'),
    ('far away', 'x: open a; node a -v south; ipc subspace -v 0 -0.9; move 100 700; press; release; gets a'),
]


class Canvas(Row):
    def plane(self, *want):
        self.compare(('x', 'y', 'width', 'height'), want)
        assert '(' in ' '.join(want) or all(part[-1] for part in self.shape()), self.shape()

    def heights(self, *want):
        got = ', '.join(f'{name} {h}' for name, h, _ in self.shape('height'))
        assert got == ' '.join(want), f'the heights are {got}'

    def fails(self, *command):
        assert not self.command(*command)['ok'], f'{" ".join(command)} works'

    def above(self, name, y):
        self.wait(lambda: self.windows()[name]['box']['y'] < int(y), f'{name} above {y}')

    def sleep(self, seconds):
        time.sleep(float(seconds))

    def begin(self):
        self.x_y = 0, 0
        self.move(640, 710)
        self.fake('swipe', 'begin', 3)

    def pan(self, x, y, ms):
        was, self.x_y = self.x_y, (int(x), int(y))
        self.fake('swipe', 'update', self.x_y[0] - was[0], self.x_y[1] - was[1], ms)

    def color(self, x, y, want):
        self.until(lambda: self.look(LEFT, x, y, 8, 8) == want, lambda: f'{want} at {x}, {y}, not {self.look(LEFT, x, y, 8, 8)}')

    def corner(self, x, y):
        """A window begins here at its left side or its top, with a border of 6 pixels and then grey."""
        def now():
            return pixels_of(self.capture(LEFT), '808080')
        x, y = int(x), int(y)
        self.until(lambda: self.look(LEFT, x + 1, y + 2, 3, 3) not in ('808080', '000000') and (self.look(LEFT, x + 12, y + 12, 4, 4) == '808080'),
                   lambda: f'a corner at {x}, {y}, not {self.look(LEFT, x + 1, y + 2, 3, 3)}; {now()} grey pixels')

    def reset(self):
        super().reset()
        self.do('ipc subspace -f two; ipc subspace -l canvas; ipc subspace -f side; ipc subspace -l canvas; ipc subspace -f one; ipc subspace -l canvas; '
                'ipc config canvas.width 0.5; ipc config canvas.height 1; ipc config canvas.free_placement false; ipc config outer_gap 0; ipc config inner_gap 0; forget')


def edges(stage):
    """A window over any edge ends there: its own monitor shows what it shows of a floating window at the same place, which has no
    limits, and the next monitor shows nothing of it."""
    wrong = []
    stage.do('ipc config corner.radius 24; ipc config shadow.enabled true; ipc config shadow.blur_sigma 6; ipc config blur.enabled true; '
             'ipc config blur.tiled_backdrop exact; ipc rule -a * opacity=0.8')
    for scale, turn, side, place, view in (('1', 'normal', 'right', '1280,0', '-0.7 0'), ('1.25', 'normal', 'left', '-1024,0', '0.3 0'),
                                           ('1', 'normal', 'below', '0,720', '0 -0.6'), ('1.5', '180', 'above', '0,-480', '0 0.4'), ('1.25', 'flipped', 'below', '0,576', '0 -0.6')):
        what = f'scale {scale}, {turn}, the next monitor is {side}'
        for monitor in LEFT, RIGHT:
            stage.ipc('monitor', monitor, '--scale', scale, '--transform', turn)
        stage.ipc('monitor', LEFT, '--position', '0,0')
        stage.ipc('monitor', RIGHT, '--position', place)
        stage.do('ipc subspace -f one')
        empty = pictures(stage, LEFT, RIGHT)[RIGHT]
        stage.do('open a')
        # The client draws widths in steps of 8.
        stage.node('a', '-z', 'right', -((stage.windows()['a']['box']['width'] - 12) % 8), 0)
        stage.ipc('subspace', '-v', *view.split())
        box = stage.windows()['a']['box']
        cut = pictures(stage, LEFT, RIGHT)
        stage.do('node a -t floating')
        stage.rest()
        now = stage.windows()['a']['box']
        stage.node('a', '-z', 'right', box['width'] - now['width'], 0)
        stage.node('a', '-z', 'bottom', 0, box['height'] - now['height'])
        stage.rest()
        now = stage.windows()['a']['box']
        stage.node('a', '-v', box['x'] - now['x'], box['y'] - now['y'])
        stage.box('a', *box.values())
        free = pictures(stage, LEFT, RIGHT)
        if changed(free[RIGHT], empty)[2] == 0:
            wrong.append(f'{what}: the floating window does not reach the next monitor')
        if any(changed(cut[RIGHT], empty)):
            wrong.append(f'{what}: the next monitor shows the window at {changed(cut[RIGHT], empty)}')
        if min(changed(cut[LEFT], free[LEFT])[2:]) > 1:
            wrong.append(f'{what}: it differs from a floating window at {changed(cut[LEFT], free[LEFT])}')
        stage.do('close a')
    assert not wrong, '\n'.join(wrong)


def leaves(stage):
    """What leaves or enters the view crosses no other monitor on its way."""
    wrong = []
    for steps in ('node a -f', 'node a -f; still; node c -f', 'ipc subspace -v 0.4 0.4', 'node b -v south', 'node c -v east', 'ipc subspace -l tree', 'ipc subspace -l columns', 'node c -t fullscreen',
                  f'{GRAB}; move 300 300; press; node b -z right 300 0; move 1277 300'):  # the view moves while c is still on its way
        stage.do(f'{THREE}; still; ipc config animation.profile slow')
        stage.do(steps)
        end, seen = time.monotonic() + 1.4, []
        while time.monotonic() < end:
            seen.append(pixels_of(stage.capture(RIGHT), '808080'))
        if any(seen):
            wrong.append(f'{steps}: pixels of a window on the next monitor: {seen}')
        stage.do(f'move 640 300; release; {LOOSE}; ipc config animation.profile none')
        stage.reset()
    assert not wrong, '\n'.join(wrong)


if __name__ == '__main__':
    with Canvas(CONFIG) as stage:
        part = sys.argv[1]
        if part in ('edges', 'leaves'):
            {'edges': edges, 'leaves': leaves}[part](stage)
        else:
            rows = {'commands': COMMANDS, 'pointer': POINTER, 'swipe': SWIPE, 'overview': OVERVIEW, 'x11': X11}[part]
            scroll_layout.X11 = X11
            scroll_layout.table(stage, rows)
