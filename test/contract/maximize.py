#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""node -t maximized: a tile fills the area of its monitor, keeps its place, and goes back to it.

maximize.py commands|hands|swipe|overview"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scroll_layout  # noqa: E402
from scroll_layout import LEFT, Row  # noqa: E402

CONFIG = scroll_layout.CONFIG.replace('"columns"', '"tree"') + '''config{outer_gap = 10, inner_gap = 10, ["canvas.height"] = 0.5}
layout("thirds", function(area, windows)
    local boxes, width = {}, math.floor(area.width / #windows)
    for i = 1, #windows do boxes[i] = {x = (i - 1) * width, y = 0, width = width, height = area.height} end
    return boxes
end)
rule("d", {state = "maximized"})
'''
# `keep`: the box and the visibility of each window. `filled a`: a fills its monitor, and the other windows have the boxes that
# they had. `kept`: all is as before. The monitor is 1280x720.
THREE = 'open a; open b; open c; node b -f; keep'
MAX = 'node b -t maximized; filled b'
LAYOUTS = ('tree', 'monocle', 'columns', 'canvas', 'thirds')
COMMANDS = [
    # First: the end of a row takes all rules away.
    ('a rule of the config', 'open a; open d; box d 10 10 1260 700; is_ d maximized True; is_ a visible False; node d -t maximized; box d 645 10 625 700'),
    *[(f'and back, {layout}', f'ipc subspace -l {layout}; {THREE}; {MAX}; state b maximized; node b -t maximized; kept; focus b; state b tiled') for layout in LAYOUTS],
    *[(f'the focus on another tile ends it, {layout}', f'ipc subspace -l {layout}; {THREE}; {MAX}; node a -f; is_ b maximized False; is_ a visible True; node b -f; is_ b visible True{"" if layout == "columns" else "; kept"}')
      for layout in LAYOUTS],
    ('below a bar', f'start bar; bar: layer bar top 32; {THREE}; node b -t maximized; box b 10 42 1260 668; node b -t maximized; kept; bar: close bar'),
    ('a direction goes on from its place', f'ipc subspace -l columns; {THREE}; {MAX}; node -f west; focus a; is_ b maximized False'),
    ('the focus on another workspace, monitor or floating window leaves it', f'ipc subspace -f side; open s; ipc subspace -f one; open f fixed; {THREE}; {MAX}; is_ f visible True; node f -f; focus f; filled b; ipc subspace -f two; '
     'ipc subspace -f one; filled b; ipc subspace -f side; focus s; filled b; node b -f; node b -t maximized; kept'),
    ('a dialog opens above it', f'{THREE}; {MAX}; open f fixed; focus f; is_ f visible True; filled b; close f; focus b; filled b'),
    ('a new tile ends it', f'{THREE}; {MAX}; open d; focus d; is_ b maximized False; is_ a visible True; is_ d visible True'),
    ('one that gets no focus waits behind it', f'{THREE}; {MAX}; ipc subspace -f side; ipc rule -a d workspace=one; open d; filled b; is_ d visible False; node b -t maximized; is_ d visible True'),
    ('one behind it floats, and then shows above it', f'{THREE}; {MAX}; node a -t floating; is_ a visible True; is_ b maximized True; is_ c visible False; node a -t tiled; filled b; node b -t maximized; kept'),
    ('it closes', f'{THREE}; {MAX}; close b; is_ a visible True; is_ c visible True'),
    ('one behind it closes', f'{THREE}; {MAX}; close a; keep; filled b; node b -t maximized; is_ c visible True'),
    *[(f'node {step} ends it first', f'{THREE}; {MAX}; node b {step}; is_ b maximized False; is_ a visible True; is_ c visible True')
      for step in ('-v west', '-r 0.6', '-z left -40 0', '-s a', '-D a south')],
    ('a refused command leaves it on its monitor', 'ipc subspace -f pair; ipc config layout.span true; ipc subspace -l columns; open a; open b; open c; node c -t maximized; '
     'box c 1290 10 1260 700; close a; fails node c -s nobody; box c 1290 10 1260 700; is_ c maximized True; ipc config layout.span false'),
    ('and it is no newer than before', 'ipc subspace -f pair; ipc config layout.span true; ipc subspace -l columns; open a; open b; open c; open d; node b -f; node b -t maximized; open f fixed; node d -t maximized; '
     'is_ b maximized True; is_ d maximized True; fails node b -s nobody; monitors SIGHUP 1; is_ d maximized True; is_ b maximized False; monitors SIGUSR2 2; ipc config layout.span false'),
    ('to another workspace', f'{THREE}; {MAX}; node b -w two; is_ a visible True; is_ c visible True; ipc subspace -f two; filled b; node b -t maximized; box b 10 10 1260 700; is_ b maximized False'),
    ('to another monitor, where it ends an older one', f'ipc subspace -f side; open s; open t; node t -t maximized; ipc subspace -f one; {THREE}; {MAX}; node b -m HEADLESS-2; is_ a visible True; '
     'box b 1290 10 1260 700; is_ b maximized True; is_ t maximized False; is_ t visible False; is_ s visible False; node b -t maximized; is_ t visible True; is_ s visible True'),
    ('below fullscreen', f'{THREE}; {MAX}; node b -t fullscreen; box b 0 0 1280 720; is_ b maximized True; node b -t fullscreen; filled b; node b -t maximized; kept'),
    ('it ends below fullscreen', f'{THREE}; node b -t fullscreen; node b -t maximized; is_ b maximized True; node a -f; is_ b maximized False; node b -f; node b -t fullscreen; kept'),
    *[(f'node -t {state} ends it', f'{THREE}; {MAX}; node b -t {state}; is_ b maximized False; is_ a visible True; state_of b {state}; node b -t tiled; kept') for state in ('tiled', 'pseudo_tiled', 'floating')],
    ('hidden, and shown again', f'{THREE}; {MAX}; node b -g minimized=on; is_ a visible True; is_ c visible True; node b -f; filled b; node b -t maximized; kept'),
    *[(f'its monitor goes and comes back, {layout}', f'ipc subspace -f side; ipc subspace -l {layout}; {THREE}; node b -t maximized; box b 1290 10 1260 700; monitors SIGHUP 1; monitors SIGUSR2 2; '
       'box b 1290 10 1260 700; is_ a visible False; node b -f; node b -t maximized; kept') for layout in ('tree', 'columns', 'canvas')],
    ('another layout meanwhile', f'ipc subspace -l canvas; {THREE}; {MAX}; ipc subspace -l tree; box b 10 10 1260 700; is_ a visible False; ipc subspace -l canvas; filled b; node b -t maximized; kept'),
    ('a canvas shows no other part', f'ipc subspace -l canvas; {THREE}; {MAX}; fails subspace -v 0.1 0; node b -t maximized; ipc subspace -v 0.1 0'),
    ('a rule', f'open a; w: listen sizes; ipc rule -a d state=maximized; forget; open d; box d 10 10 1260 700; is_ d maximized True; is_ a visible False; heard w size d 1248 688; '
     'only size d 1248 688; node d -t maximized; is_ a visible True; box d 645 10 625 700'),
    ('a floating one keeps its box, and hides nothing', f'{THREE}; node b -t floating; still; keep; node b -t maximized; box b 10 10 1260 700; is_ a visible True; is_ b state floating; node a -f; '
     'is_ b maximized True; node b -f; node b -t maximized; kept'),
    ('a row over two monitors: one tile for each', 'ipc subspace -f pair; ipc config layout.span true; ipc subspace -l columns; open a; open b; open c; open d; node d -f; keep; node d -t maximized; '
     'box d 1290 10 1260 700; is_ c visible False; is_ a visible True; is_ b visible True; node a -f; is_ d maximized True; node b -t maximized; box b 10 10 1260 700; is_ a visible False; '
     'is_ d maximized True; node b -t maximized; node c -f; is_ d maximized False; is_ d visible True; node d -f; kept; ipc config layout.span false'),
]
ON_B = 'to b 60 60; press; release; settle'
POINTER = 'ipc config pointer.right_drag resize_side; hand: modifiers 64'
HANDS = [
    ('the button of the program', f'{THREE}; {ON_B}; w: maximize b; filled b; w: restore b; kept'),
    ('a key of the program', f'{THREE}; key 30; w: maximize b; filled b; key 30; w: restore b; kept'),
    ('not without a press since it opened', f'move 300 300; press; release; {THREE}; w: maximize c; settle; kept'),
    ('not with a press in another window', f'open z program; {THREE}; to b 60 60; press; release; z: maximize z; settle; kept'),
    ('a drag ends it', f'ipc subspace -l columns; {THREE}; {MAX}; {POINTER}; move 640 300; press; move 660 300; is_ b maximized False; is_ c visible True; release; hand: modifiers 0'),
    ('a resize too', f'{THREE}; {MAX}; {POINTER}; move 100 300; press 273; move 90 300; is_ b maximized False; is_ a visible True; release 273; hand: modifiers 0'),
    ('the windows behind it get no frames', f'{THREE}; {MAX}; still; w: draw a; silent a; node b -t maximized; heard w frame a'),
    ('its slow animation hides them, and shows them again', f'{THREE}; ipc config animation.profile slow; {MAX}; front b; node b -t maximized; front b; kept; still; kept; ipc config animation.profile none'),
]
SWIPE = [
    *[(f'the swipe pulls the workspace, {layout}', f'ipc subspace -l {layout}; {THREE}; {MAX}; begin; fingers 900 900; fake swipe end 1200; on two; ipc subspace -f one; filled b; node b -t maximized; kept')
      for layout in ('columns', 'canvas')],
]
OVERVIEW = [
    *[(f'the tiles are at their places, {layout}', f'ipc subspace -l {layout}; {THREE}; ipc overview open; learn; ipc overview close; still; {MAX}; ipc overview open; same b; '
       f'ipc overview close; still; filled b; node b -t maximized; kept') for layout in ('tree', 'columns', 'canvas')],
    ('a click on another one ends it', f'{THREE}; {MAX}; ipc overview open; settle; still; click a; focus a; is_ b maximized False; is_ a visible True'),
]


class Maximize(Row):
    def seen(self):
        return {name: (*w['box'].values(), w['visible']) for name, w in self.windows().items()}

    def keep(self):
        self.was = self.seen()

    def kept(self):
        self.until(lambda: self.seen() == self.was and not any(w['maximized'] for w in self.windows().values()), lambda: f'{self.was}, not {self.seen()}')

    def filled(self, name):
        layout = next(s['layout'] for s in self.state().subspaces.values() if s['id'] == self.windows()[name]['subspace']['id'])
        box = (0, 0, 1280, 720) if layout == 'monocle' else (10, 10, 1260, 700)

        def now():
            windows, seen = self.windows(), self.seen()
            here = [n for n, w in windows.items() if w['state'] != 'floating' and w['subspace']['id'] == windows[name]['subspace']['id'] and n != name]
            return (windows[name]['maximized'] and windows[name]['state'] == 'tiled' and seen[name] == (*box, True) and
                    all(not seen[n][-1] and seen[n][:-1] == self.was.get(n, seen[n])[:-1] for n in here))
        self.until(now, lambda: f'{name} to fill its monitor: {self.seen()}, before {self.was}')

    def state(self, name=None, want=None):
        """Without a name: what the stream says."""
        if name is None:
            return super().state()
        root = self.root(self.windows()[name]['id'])
        got = next((over for over in ('fullscreen', 'maximized') if root[over]), root['state'])
        assert got == want, f'query -T says {got} for {name}, not {want}'

    def state_of(self, name, want):
        self.is_(name, 'state', want)

    def fails(self, *command):
        ids = {name: window['id'] for name, window in self.windows().items()}
        assert not self.command(*(ids.get(word, word) for word in command))['ok'], f'{" ".join(command)} works'

    def open(self, name, *how):
        """Also a program of its own."""
        if how == ('program',):
            self.start(name)('open', name)
            self.wait(lambda: name in self.windows(), name)
        else:
            super().open(name, *how)

    def close(self, name, client='w'):
        super().close(name, name if name in self.named and name != 'w' else client)

    def front(self, name):
        """Above the tiles that go or come, on its way too."""
        stack = next(m['stack'] for m in self.state().monitors.values() if m['connector'] == LEFT)
        assert stack[0] == self.windows()[name]['id'], f'{name} is not in front: {stack}'

    def silent(self, name):
        self.settle()
        self.still()
        assert f'frame {name}' not in self.named['w'].events, f'{name} got a frame'

    def only(self, *event):
        """The client got no other event of this kind for this window."""
        self.settle()
        got = [e for e in self.named['w'].events if e.startswith(' '.join(event[:2]) + ' ')]
        assert got == [' '.join(event)], got

    def cards(self):
        """Where the windows are in the Overview."""
        self.settle()
        self.still()
        state = self.state()
        return {state.windows[id]['app_id']: card['box'] for id, card in state.cards.items()}

    def learn(self):
        self.places = self.cards()

    def same(self, name):
        """The one that is maximized is in the middle of its place, and not stretched."""
        got = self.cards()
        small, place = got.pop(name), self.places.pop(name)
        assert got == self.places, f'the cards are at {got}, not at {self.places}'
        for at, size in (('x', 'width'), ('y', 'height')):
            assert abs(place[at] + place[size] / 2 - small[at] - small[size] / 2) <= 1.5 and small[size] <= place[size] + 2, f'{small} is not in {place}'
        assert abs(small['width'] / small['height'] - 1248 / 688) < .05, f'{small} is stretched'

    def reset(self):
        self.was = {}
        super().reset()
        self.do('ipc subspace -f pair; ipc subspace -l tree; ipc subspace -f two; ipc subspace -l tree; ipc subspace -f side; ipc subspace -l tree; '
                'ipc subspace -f one; ipc subspace -l tree; ipc config animation.profile none; forget')


if __name__ == '__main__':
    with Maximize(CONFIG) as stage:
        scroll_layout.table(stage, {'commands': COMMANDS, 'hands': HANDS, 'swipe': SWIPE, 'overview': OVERVIEW}[sys.argv[1]])
