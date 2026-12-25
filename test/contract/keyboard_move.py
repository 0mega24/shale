#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A window moves by a command and by a chord as a drag with the pointer moves it.

`node -v DIR` drops a tiled window on the near edge of its neighbour, swaps the two when they are in that
order already, crosses to the next monitor at the edge, and moves a floating window by `move_step`.
`node -D WINDOW ZONE` is the drop of a drag. `node --pick-place` takes the target and the zone from the keyboard. The
stream says which keys work, for the letters of a shell. shale draws only the place where the window goes."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, changed  # noqa: E402
from stage import Stage  # noqa: E402

PLACES = {(0, 0, 1280, 720): 'west', (1280, 0, 1280, 720): 'east', (0, 0, 640, 720): 'left', (640, 0, 640, 720): 'right',
          (0, 0, 1280, 360): 'top', (0, 360, 1280, 360): 'bottom'}
H, J, K, L, SPACE, ESCAPE, BACK = (f'key {code}' for code in (35, 36, 37, 38, 57, 1, 14))
DRAG = 'to B 300 300; hand: modifiers 64; press; to A 340 300; to A 300 300'
DROP = 'release; hand: modifiers 0'
# Of the mode, with A on the left and B on the right: the targets of B, and the edges of A.
TARGETS = 'chord target h=0,0,640,720 l=1280,0,1280,720'
EDGES = 'chord edge h=0,0,192,720 j=0,528,640,192 k=0,0,640,192 space=192,192,256,336'
MIDDLE = 'seen 192 192 256 336'
# The steps (Stage.do), then the windows: their places, or the mode of one that is not tiled. The star has the focus.
ROWS = [
    ('west of A: the two change places', 'node B -v west', 'A right, *B left'),
    ('nothing is west of it', 'refused B -v west', 'A right, *B left'),
    ('back', 'node B -v east', 'A left, *B right'),
    ('to the next monitor', 'node B -v east', 'A west, *B east'),
    ('the monitor in the west', 'ipc monitor -f west', '*A west, B east'),
    ('from the east it comes to the east edge', 'node B -v west', 'A left, *B right'),
    ('a drop on an edge', 'node B -D A north', 'A bottom, *B top'),
    ('the two change places', 'node B -s A', 'A top, *B bottom'),
    ('no such edge', 'refused B -D A diagonal', 'A top, *B bottom'),
    ('escape ends the chord, and h is a key again', f'node B --pick-place; {K}; {ESCAPE}; {H}', 'A top, *B bottom'),
    ('A, then its west edge', f'node A -D B west; chord -; plain; node B --pick-place; {TARGETS}; seen; {H}; {EDGES}; '
     f'{MIDDLE}; {BACK}; {TARGETS}; seen; {H}; {EDGES}; {MIDDLE}; {H}; chord -', 'A right, *B left'),
    ('the boxes follow the windows', f'node B -v east; ipc config outer_gap 40; plain; ipc config outer_gap 0; '
     f'node B --pick-place west; {EDGES}; ipc config outer_gap 40; '
     'chord edge h=40,40,180,640 j=40,500,600,180 k=40,40,600,180 space=220,220,240,280; seen 220 220 240 280; '
     f'{ESCAPE}; chord -; seen; ipc config outer_gap 0; node B -v west', 'A right, *B left'),
    ('the target closes', f'node B -v east; plain; hand: open D; node B --pick-place south; chord edge h=640,360,108,360 j=640,612,640,108 '
     f'l=1172,360,108,360 space=748,468,424,144; hand: close D; {TARGETS}; seen; {ESCAPE}; chord -', 'A left, *B right'),
    ('the window that moves closes', 'hand: open D; node D --pick-place north; hand: close D; chord -; seen; node B -v west',
     'A right, *B left'),
    ('A, then its south edge', f'node B --pick-place; {L}; {J}', 'A top, *B bottom'),
    ('a chord with its target', f'node B --pick-place north; {SPACE}', 'A bottom, *B top'),
    ('no target there', 'refused B --pick-place west', 'A bottom, *B top'),
    # A window that leaves the tree during its move is not dropped.
    *((f'{state} in a {way}', f'{start}; node B -t {state}; chord -; {drop}; is_ B kind {state}; node B -t tiled', 'A bottom, *B top')
      for way, start, drop in (('pick-place', 'node B --pick-place south', SPACE), ('drag', DRAG, DROP))
      for state in ('fullscreen', 'floating')),
    # A monitor without a tiled window is an empty target.
    *((f'{way} to a monitor with a {state} window', f'{first}node B -f; node B {way} east; {key}; is_ C kind {state}; '
       'monitor_of B HEADLESS-2; node B -w home', 'A left, B right')
      for state in ('fullscreen', 'floating')
      for first, way, key in ((f'node C -t {state}; ', '-v', 'rest'), ('', '--pick-place', f'chord edge space=1459,101,921,518; {SPACE}'))),
    ('the monitor with the target goes', f'node B --pick-place east; chord edge space=1459,101,921,518; monitors SIGHUP 1; '
     f'chord target h=0,0,640,720; {ESCAPE}; monitors SIGUSR2 2', 'A left, *B right'),
    ('the monitor with the window goes', 'node B -v east; node B --pick-place; chord target h=0,0,1280,720; monitors SIGHUP 1; chord -; '
     'monitors SIGUSR2 2', '*A west, B east'),
]


class Moves(Stage):
    def refused(self, name, *args):
        try:
            self.do(f'node {name} {" ".join(args)}')
        except Failed:
            return
        raise AssertionError(f'{name} {args} is no error')

    def chord(self, step, *keys):
        """What the stream says about the mode: its window B or D, the step, and the box of each key that works."""
        def now():
            move = self.state().pick_place
            return (move and [move['step'], *(f"{k['key']}={','.join(map(str, k['box'].values()))}" for k in move['next'])]) or ['-']
        self.until(lambda: now() == [step, *keys], lambda: f'{step} {keys}, not {now()}')
        names = {window['id']: name for name, window in self.by_name().items()}
        assert step == '-' or names[self.stream.pick_place['window']] in 'BD', self.stream.pick_place

    def plain(self):
        self.rest()  # the picture stands until the windows of a change have drawn
        self.still()
        self.before = self.capture()

    def seen(self, *box):
        """Since plain() only this box of the picture has changed."""
        box = tuple(map(int, box)) or (0, 0, 0, 0)
        self.until(lambda: changed(self.before, self.capture()) == box, lambda: f'{box}, not {changed(self.before, self.capture())}')

    def by_name(self):
        return {window['app_id']: window for window in self.state().windows.values()}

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
