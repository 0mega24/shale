#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The layout canvas with layout.span: one plane goes over the monitors of its workspace.

canvas_span.py commands|pointer|swipe|change|overview|stream|edge|private"""
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scroll_layout  # noqa: E402
import scroll_span  # noqa: E402
from canvas import FREE, GRAB, LOOSE, Canvas  # noqa: E402
from scroll_layout import LEFT, RIGHT  # noqa: E402
from scroll_span import FIVE, FOUR, OVER, Span  # noqa: E402
from wire import Wire  # noqa: E402

CONFIG = scroll_span.CONFIG.replace('"columns"', '"canvas"')
# Windows of half a monitor lie as in a row. `row` has the x and the width of each, `plane` also the y and the height.
TWO = 'open a; open b; plane a 0 0 640 720, b 640 0 640 720'
# b is on the right monitor, one height lower than a on the left one, and the view shows that height.
LOW = f'{TWO}; node b -m {RIGHT}; node b -v south; node a -f; plane a 0 0 640 720, (b 1280 720 640 720); ipc subspace -v 0 1'
# The last one floats on the right monitor, which goes, and is on the left one in that time.
LENT = ('ipc subspace -f ends; ipc workspace -a ends; ipc subspace -l canvas; open a; open b; open c; {0}; node {1} -t floating; is_ {1} visible True; monitors SIGHUP 1; '
        'measure; is_ {1} visible True')
COMMANDS = [
    ('a window can get the width that it has', 'open a; node a -r 0.5; box a 0 0 640 720'),
    ('the plane goes on at the next monitor', f'{FIVE}; node a -f; row a 0 640, b 640 640, c 1280 640, d 1920 640, (e 2560 640)'),
    ('the focus goes over both, and further', f'{FIVE}; node -f west; focus d; node -f west; focus c; node -f west; focus b; node -f west; focus a; '
     'row a 0 640, b 640 640, c 1280 640, d 1920 640, (e 2560 640); node -f east; node -f east; node -f east; focus d; node -f east; focus e; '
     'row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640'),
    ('a window moves over the bezel, and the tiles leave it on that monitor', f'{TWO}; node b -v east; plane a 0 0 640 720, b 1280 0 640 720; focus b; ipc subspace -l tree; '
     'box a 0 0 1280 720; box b 1280 0 1280 720; ipc subspace -l canvas; node b -v west; plane a 0 0 640 720, b 640 0 640 720; ipc subspace -l tree; box b 640 0 640 720'),
    ('-m too', f'{TWO}; node b -m {RIGHT}; plane a 0 0 640 720, b 1280 0 640 720; ipc subspace -l tree; box a 0 0 1280 720; box b 1280 0 1280 720'),
    ('the view moves on both monitors, and no tree changes', f'{FOUR}; node b -f; ipc subspace -v 0.25 0.25; plane a -320 -180 640 720, b 320 -180 640 720, c 960 -180 640 720, d 1600 -180 640 720; '
     'focus b; ipc subspace -l tree; box a 0 0 640 720; box b 640 0 640 720; box c 1280 0 640 720; box d 1920 0 640 720'),
    ('the window in the middle of the monitor gets the focus', f'{TWO}; node b -m {RIGHT}; node a -f; ipc subspace -v 0.6 0; '
     'row (a -768 640), b 512 640; focus b'),
    ('none is left there: none has it, and no other monitor gets it. A move of the view brings it back', f'{LOW}; focus None; is_ b visible True; ipc subspace -v 0 -0.5; focus a'),
    ('and so does node -f, which starts at the last window', f'{LOW}; focus None; node focused -f; focus a; plane a 0 0 640 720, (b 1280 720 640 720); ipc subspace -v 0 1; focus None; '
     'node -f east; focus b; plane (a 0 -720 640 720), b 1280 0 640 720'),
    ('a swap of the two monitors would move no window', f'{FOUR}; refused would@move@no@window@in@it subspace -s HEADLESS-1/pair; row a 0 640, b 640 640, c 1280 640, d 1920 640'),
    ('a swap puts a window where only the other monitor shows it', f'move 640 710; ipc subspace -f side; open s; ipc subspace -s {RIGHT}/pair; focus s; row_of pair s 640 640; seen {LEFT} 640-1280; seen {RIGHT}'),
    ('the second monitor shows another workspace, and comes back', f'{FIVE}; node c -f; ipc subspace -f side; row_of pair (a -640 640), b 0 640, c 640 640, (d 1280 640), (e 1920 640); '
     'ipc subspace -f pair; row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640'),
    ('fullscreen covers the monitor of the window', f'{FOUR}; node d -t fullscreen; box d 1280 0 1280 720; is_ a visible True; node d -t tiled; '
     'row a 0 640, b 640 640, c 1280 640, d 1920 640'),
    ('a floating window stays on its monitor', f'{FOUR}; node d -t floating; is_ d visible True; row a 0 640, b 640 640, c 1280 640; node d -t tiled; '
     'row a 0 640, b 640 640, c 1280 640, d 1920 640'),
    ('the second monitor goes and comes back', f'{FIVE}; node b -f; monitors SIGHUP 1; row (a -640 640), b 0 640, c 640 640, (d 1280 640), (e 1920 640); '
     'monitors SIGUSR2 2; ipc subspace -f pair; row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640'),
    ('a floating window comes to the monitor that stays, and goes home', 'ipc subspace -f ends; ipc workspace -a ends; ipc subspace -l canvas; open a; open b; open c; open d; node d -t floating; '
     'node a -f; box d 1602 144 636 432; monitors SIGHUP 1; is_ d visible True; box d 322 144 636 432; node d -f; focus d; monitors SIGUSR2 2; is_ d visible True; '
     'box d 1602 144 636 432; focus d'),
    ('a drag there takes it to no other monitor', f'{LENT.format("open d", "d")}; box d 322 144 636 432; {GRAB}; move 640 360; press; move 655 360; release; {LOOSE}; box d 337 144 636 432; monitors SIGUSR2 2; measure; box d 1617 144 636 432'),
    ('nor does an X11 window that moves itself', f'{LENT.format("old: open x", "x")}; old: box x 340 160 600 400; box x 334 154 612 412; monitors SIGUSR2 2; measure; box x 1614 154 612 412'),
    ('another height makes two canvases, and the same height one', f'{FOUR}; ipc monitor {RIGHT} --scale 1.25; focus d; ipc monitor {RIGHT} --scale 1; '
     'row a 0 640, b 640 640, c 1280 640, d 1920 640'),
    *((f'{how} after a new window: the canvases join at once, and nothing moves later', f'open a; open b; open c; node a -w one; {how} 1.25; node a -f; open d; {how} 1; '
       'row_of pair (b 640 640), c 1280 640; node d -i; row_of pair (b 640 640), c 1280 640')
      for how in (f'ipc monitor {RIGHT} --scale', 'reload', 'tool')),
    ('and with the end of a mirror', f'open a; open b; open c; node a -w one; ipc monitor {RIGHT} --scale 1.25; node a -f; open d; ipc monitor {RIGHT} --mirror {LEFT}; '
     f'ipc monitor {RIGHT} --scale 1; ipc monitor {RIGHT} --mirror off; row_of pair (b 640 640), c 1280 640; node d -i; row_of pair (b 640 640), c 1280 640'),
    ('also the windows of a workspace that is not in front', f'open a; open b; open c; node a -w one; ipc monitor {LEFT} --scale 1.5; node a -f; open d; ipc monitor {LEFT} --scale 1; '
     'row_of pair (b 640 640), c 1280 640; node d -i; row_of pair (b 640 640), c 1280 640'),
    ('a reload that changes no monitor moves no window', f'open a; open b; open c; ipc monitor {RIGHT} --scale 1.25; open d; reload 1.25; reload 1.25; '
     'row a 0 640, b 640 640, c 1280 512, d 1792 512; reload 1'),
    ('with free placement a window goes to any place of both, and that stays', f'open a; ipc config canvas.height 0.5; open b; {FREE}; node b -v 900 30; plane a 0 0 640 720, b 1540 30 640 360; ipc subspace -l tree; '
     'box a 0 0 1280 720; box b 1280 0 1280 720; ipc subspace -l canvas; plane a 0 0 640 720, b 1540 30 640 360; monitors SIGHUP 1; monitors SIGUSR2 2; ipc subspace -f pair; '
     'plane a 0 0 640 720, b 1540 30 640 360; ipc config layout.span false; ipc config layout.span true; plane a 0 0 640 720, b 1540 30 640 360; node b -v -900 0; plane a 0 0 640 720, b 640 30 640 360'),
    ('two canvases become one, and each monitor shows what it did', f'ipc config layout.span false; {TWO}; ipc monitor -f {RIGHT}; open c; open d; row_of pair a 0 640, b 640 640, c 1280 640, d 1920 640; '
     'ipc config layout.span true; row a 0 640, b 640 640, c 1280 640, d 1920 640; node a -f; node b -v east; row (a -640 640), c 640 640, d 1280 640, b 1920 640'),
    ('another layout, and back', f'{FIVE}; ipc subspace -l tree; ipc subspace -l canvas; row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640; ipc subspace -l columns; '
     'layout columns; ipc subspace -l canvas; row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640'),
]
POINTER = [
    ('with free placement a window stays where it is let go, also over the bezel', f'{TWO}; {FREE}; {GRAB}; move 960 300; press; move 1700 340; release; {LOOSE}; plane a 0 0 640 720, b 1380 40 640 720; '
     f'{GRAB}; move 1500 300; press; move 1300 300; release; {LOOSE}; plane a 0 -40 640 720, b 1180 0 640 720'),
    ('a click on the other half brings the window in view', f'{OVER}; move 1400 300; forget; press; release; heard w press b; focus b; row a -256 640, b 384 896'),
    ('a hover there gives the focus and moves nothing', f'{OVER}; ipc config focus_follows_pointer true; move 300 300; move 1400 300; focus b; row a 0 640, b 640 896'),
    ('a drag to the other monitor, and the tiles leave it there', f'{TWO}; {GRAB}; move 960 300; press; move 1700 300; release; {LOOSE}; plane a 0 0 640 720, b 1280 0 640 720; focus b; '
     'ipc subspace -l tree; box a 0 0 1280 720; box b 1280 0 1280 720'),
    ('the view stands still at the bezel', f'{TWO}; {GRAB}; move 960 300; press; move 1277 300; sleep .3; move 1283 300; sleep .3; row a 0 640, b 640 640; move 960 300; release; {LOOSE}'),
    ('and goes along at the outer edge, on both monitors', f'{TWO}; {GRAB}; move 960 300; press; move 2557 300; west_of a -300; move 2300 300; release; {LOOSE}; focus b'),
    ('and the windows that nobody sees go along', f'{FIVE}; {GRAB}; move 960 300; press; move 2557 300; west_of a -900; move 2300 300; release; {LOOSE}'),
]
SWIPE = [
    ('both monitors follow the fingers', f'{FOUR}; node a -f; begin; pan -300 0 900; joint {LEFT} 340; joint {RIGHT} 340; fake swipe end 1200; '
     f'row a -300 640, b 340 640, c 980 640, d 1620 640; joint {LEFT} 340; joint {RIGHT} 340'),
    ('up and down too', f'{FOUR}; begin; pan 0 200 900; tint {LEFT} 300 80; tint {RIGHT} 300 80; fake swipe end 1200; plane a 0 200 640 720, b 640 200 640 720, c 1280 200 640 720, d 1920 200 640 720'),
    ('the window in the middle of the monitor of the focus gets it', f'{FOUR}; node a -f; begin; pan -700 0 900; fake swipe end 1200; focus c; row (a -700 640), b -60 640, c 580 640, d 1220 640'),
    ('a window that comes back under the fingers and out of view goes along', f'{FIVE}; node a -g minimized=on; node e -f; begin; pan -100 0 900; node a -g minimized=off; fake swipe end 1200; '
     'row (a -740 640), b -100 640, c 540 640, d 1180 640, e 1820 640'),
]


class Plane(Span, Canvas):
    def begin(self):
        super().begin()
        self.far = 0

    def refused(self, why, *command):
        answer = self.command(*command)
        assert not answer['ok'] and why.replace('@', ' ') in str(answer), answer

    def reload(self, scale):
        """init.lua gives the right monitor this scale."""
        (self.path/'config/shale/init.lua').write_text(f'config("animation.profile", "none")\nconfig{{border_width = {self.border}, outer_gap = 0}}\n'
                                                       f'{CONFIG}monitor("unknown:unknown:{RIGHT}", {{scale = {scale}}})\n')
        self.signal(signal.SIGUSR1)
        self.scaled(scale)

    def tool(self, scale):
        """A display tool gives it to the right monitor."""
        wire = Wire(self)
        for step in ('bind t zwlr_output_manager_v1', 'expect t.head $right', 'expect t.head $left', 'expect t.done $now', 't.create_configuration c $now',
                     'c.enable_head l $left', 'c.enable_head r $right', f'r.set_scale {scale}', 'c.apply', 'expect c.succeeded'):
            wire(*step.split())
        wire.close()
        self.scaled(scale)

    def scaled(self, scale):
        self.until(lambda: next(m['scale'] for m in self.state().monitors.values() if m['connector'] == RIGHT) == float(scale), f'the scale {scale}')
        self.stream.catch_up()

    def west_of(self, name, x):
        self.wait(lambda: self.windows()[name]['box']['x'] < int(x), f'{name} left of {x}')

    def reset(self):
        if not all(monitor['in_use'] for monitor in self.state().monitors.values()):
            self.do('monitors SIGUSR2 2')  # the row stopped before it did
        self.measure()
        if 'x' in self.windows():
            self.close('x', 'old')
        self.do('ipc config layout.span true')
        super().reset()
        self.do('ipc subspace -l canvas')


if __name__ == '__main__':
    with Plane(CONFIG) as stage:
        part = sys.argv[1]
        if part == 'commands':
            stage.x11_display()
            stage.start('old', program='X11_TEST_CLIENT_BIN')
        if part in ('edge', 'private'):
            getattr(scroll_span, part)(stage)
        elif part == 'told':
            scroll_span.told(stage, scroll_span.TOLD)
        elif part == 'stream':
            scroll_span.stream(stage, 'a')
        else:
            scroll_layout.table(stage, {'commands': COMMANDS, 'pointer': POINTER, 'swipe': SWIPE, 'change': scroll_span.CHANGE,
                                       # A window on a canvas that gets narrower leaves the others where they are.
                                       'overview': [row for row in scroll_span.OVERVIEW if '0.36' not in row[1]]}[part])
