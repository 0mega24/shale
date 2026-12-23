#!/usr/bin/env python3
"""A window moves by a command and by a chord as a drag with the pointer moves it.

`node -v DIR` drops a tiled window on the near edge of its neighbour, swaps the two when they are in that
order already, crosses to the next monitor at the edge, and moves a floating window by `move_step`.
`node -D WINDOW ZONE` is the drop of a drag. `node --chord` takes the target and the zone from the keyboard."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import capture, pixel  # noqa: E402
from session import Failed  # noqa: E402
from stage import Stage  # noqa: E402

PLACES = {(0, 0, 1280, 720): 'west', (1280, 0, 1280, 720): 'east', (0, 0, 640, 720): 'left', (640, 0, 640, 720): 'right',
          (0, 0, 1280, 360): 'top', (0, 360, 1280, 360): 'bottom'}
H, J, K, L, SPACE, ESCAPE, BACK = (f'key {code}' for code in (35, 36, 37, 38, 57, 1, 14))
DRAG = 'to B 300 300; hand: modifiers 64; press; to A 340 300; to A 300 300'
DROP = 'release; hand: modifiers 0'
# The steps (Stage.do), then the windows: their places, or the mode of one that is not tiled. The star has the focus.
ROWS = [
    ('west of A: the two change places', 'node B -v west', 'A right, *B left'),
    ('nothing is west of it', 'refused B -v west', 'A right, *B left'),
    ('back', 'node B -v east', 'A left, *B right'),
    ('to the next monitor', 'node B -v east', 'A west, *B east'),
    ('the monitor in the west', 'ipc monitor -f west', '*A west, B east'),
    ('from the east it comes to the east edge', 'node B -v west', 'A left, *B right'),
    ('a drop on an edge', 'node B -D A north', 'A bottom, *B top'),
    ('a drop on the middle', 'node B -D A', 'A top, *B bottom'),
    ('no such edge', 'refused B -D A diagonal', 'A top, *B bottom'),
    ('escape ends the chord, and h is a key again', f'node B --chord; {K}; {ESCAPE}; {H}', 'A top, *B bottom'),
    ('A, then its west edge', f'node A -D B west; badge -; node B --chord; badge h; {H}; badge space; {H}; badge -',
     'A right, *B left'),
    ('A, then its south edge', f'node B --chord; {L}; {J}', 'A top, *B bottom'),
    ('a chord with its target', f'node B --chord north; {SPACE}', 'A bottom, *B top'),
    ('back to the choice of a target', f'node B --chord; {J}; {BACK}; {ESCAPE}', 'A bottom, *B top'),
    ('no target there', 'refused B --chord west', 'A bottom, *B top'),
    # A window that leaves the tree during its move is not dropped.
    *((f'{state} in a {way}', f'{start}; node B -t {state}; {drop}; mode B {state}; node B -t tiled', 'A bottom, *B top')
      for way, start, drop in (('chord', 'node B --chord south', SPACE), ('drag', DRAG, DROP))
      for state in ('fullscreen', 'floating')),
    # A monitor without a tiled window is an empty target.
    *((f'{way} to a monitor with a {state} window', f'{first}node B -f; node B {way} east; {key}; mode C {state}; '
       'monitor_of B HEADLESS-2; node B -w home', 'A left, B right')
      for state in ('fullscreen', 'floating')
      for first, way, key in ((f'node C -t {state}; ', '-v', 'rest'), ('', '--chord', SPACE))),
]
LETTERS = {'h': 'X.... X.... X.XX. XX..X X...X X...X X...X', 'space': '..... ..... ..... ..... X...X X...X XXXXX', '-': None}


class Moves(Stage):
    def refused(self, name, *args):
        try:
            self.do(f'node {name} {" ".join(args)}')
        except Failed:
            return
        raise AssertionError(f'{name} {args} is no error')

    def badge(self, letter):
        """The cells that are lit in the middle of A, or None without the dark ground of a badge."""
        box = self.windows()['A']['rectangle']
        left, top = box['x'] + box['width'] // 2 - 5, box['y'] + box['height'] // 2 - 7

        def lit():
            frame = capture(self.env)
            if max(pixel(frame, left - 5, top - 4)) > 20:
                return None
            return ' '.join(''.join('X' if min(pixel(frame, left + 2 * x, top + 2 * y)) > 250 else '.' for x in range(5))
                            for y in range(7))
        self.until(lambda: lit() == LETTERS[letter], lambda: f'the badge {letter}, not {lit()}')

    def by_name(self):
        return {window['app_id']: window for window in self.state().windows.values()}

    def mode(self, name, want):
        window = self.by_name()[name]
        assert want == ('fullscreen' if window['fullscreen'] else window['mode']), (want, window)

    def monitor_of(self, name, want):
        state = self.state()
        assert state.monitors[str(self.by_name()[name]['monitor'])]['connector'] == want, (name, want, state.windows)

    def places(self):
        return ', '.join('*' * (window['id'] == self.stream.focus['window']) + name + ' ' +
                         PLACES.get(tuple(window['box'].values()), str(window['box']))
                         for name, window in sorted(self.by_name().items()) if name != 'C')


with Moves('config("move_step", 37) workspace("home", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})') as stage:
    stage.ipc('subspace', '-f', 'home')
    stage.named['hand'] = stage.hand
    for name in 'AB':
        stage.open(name)
    for what, steps, want in ROWS:
        if what.endswith('to a monitor with a fullscreen window') and 'C' not in stage.windows():
            stage.ipc('monitor', '-f', 'east')
            stage.open('C')
        stage.do(steps)
        stage.wait(lambda: stage.places() == want, lambda: f'{what}: {stage.places()}, not {want}')

    stage.node('A', '-t', 'floating')
    before = stage.by_name()['A']['box']
    stage.node('A', '-v', 'east')
    after = stage.by_name()['A']['box']
    assert after == before | {'x': before['x'] + 37}, (before, after)
