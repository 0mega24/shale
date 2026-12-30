#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The layout columns: the windows of a subspace are columns in a row that is wider than its monitor.

scroll_layout.py commands|pointer|x11|private|side_by_side|overview|swipe|menus|leaves|edge left|edge right"""
import os
import signal
import sys
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import changed, pixels_of  # noqa: E402
from stage import Stage  # noqa: E402

LEFT, RIGHT = 'HEADLESS-1', 'HEADLESS-2'
CONFIG = '''config{["corner.radius"] = 0, ["layout.default"] = "columns", ["gestures.follow_fingers"] = true}
workspace("one", {"HEADLESS-1"}) workspace("two", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})
workspace("pair", {"HEADLESS-1"}, {"HEADLESS-2", "HEADLESS-1"})
animation("slow", {open = {tracks = {"opacity"}, duration_ms = 1200, curve = "linear"},
    close = {tracks = {"opacity"}, duration_ms = 1200, curve = "linear"}, geometry = {tracks = {"scale"}, duration_ms = 1200}})
'''
# `row` has the windows from the left, each with its x and its width; one in brackets is out of view. The monitor is 1280 wide.
COMMANDS = [
    ('a new column does not touch the others', 'open a; row a 0 640; open b; row a 0 640, b 640 640; '
     'open c; row (a -640 640), b 0 640, c 640 640; node a -f; row a 0 640, b 640 640, (c 1280 640)'),
    ('it opens at the right of the focus', 'open a; open b; node a -f; open c; row a 0 640, c 640 640, (b 1280 640)'),
    ('the row moves only as far as it must', 'open a; open b; open c; node b -f; row (a -640 640), b 0 640, c 640 640; '
     'node a -f; row a 0 640, b 640 640, (c 1280 640); node b -f; row a 0 640, b 640 640, (c 1280 640)'),
    ('a close gives the focus and the view back', 'open a; open b; open c; node a -f; node c -f; close c; focus a; row a 0 640, b 640 640'),
    ('the focus goes along the row and then to the next monitor', 'ipc config navigation.cross_monitor true; open a; open b; open c; '
     'node -f west; focus b; node -f west; focus a; row a 0 640, b 640 640, (c 1280 640); node -f east; node -f east; focus c; '
     'ipc subspace -f side; open d; ipc subspace -f one; focus c; node -f east; focus d; node -f west; focus c; ipc config navigation.cross_monitor false'),
    ('a window moves along the row', 'open a; open b; open c; node c -v west; row (a -640 640), c 0 640, b 640 640; '
     'node c -v west; row c 0 640, a 640 640, (b 1280 640)'),
    ('into a column, and out of it', 'open a; open b; open c; node c -D b south; row a 0 640, b 640 640, c 640 640; box b 640 0 640 360; '
     'box c 640 360 640 360; node -f north; focus b; node c -f; node c -v west; row (a -640 640), c 0 640, b 640 640'),
    ('the width of a column', 'open a; open b; node a -f; node a -r 0.25; row a 0 320, b 320 640; node a -r next; row a 0 427, b 427 640; '
     'node a -r next; node a -r next; row a 0 853, b 853 640; node a -r next; node a -r next; row a 0 427, b 427 640; '
     'node a -r prev; row a 0 1280, (b 1280 640)'),
    ('an edge changes the column at its left', 'open a; open b; open c; open d; node b -f; node b -z right -100 0; row (a -640 640), b 0 540, c 540 640, d 1180 640; '
     'node b -z right 100 0; row (a -640 640), b 0 640, c 640 640, (d 1280 640)'),
    ('fullscreen and back', 'open a; open b; open c; node c -t fullscreen; box c 0 0 1280 720; node c -t tiled; '
     'row (a -640 640), b 0 640, c 640 640'),
    ('fullscreen of a column out of view', 'open a; open b; open c; node a -t fullscreen; node a -f; focus a; is_ a visible True; box a 0 0 1280 720; '
     'node a -t tiled; row a 0 640, b 640 640, (c 1280 640); ipc config animation.profile slow; node c -t fullscreen; node c -f; focus c; '
     'is_ c visible True; still; is_ c visible True; ipc config animation.profile none; node c -t tiled; row (a -640 640), b 0 640, c 640 640'),
    ('the setting changes the layout of a subspace', 'open a; open b; open c; ipc config layout.default tree; layout tree; ipc config layout.default monocle; '
     'layout monocle; ipc config layout.default columns; layout columns; row (a -640 640), b 0 640, c 640 640'),
    ('the row follows a fullscreen column that gets the focus', 'open a; open b; open c; open d; node a -t fullscreen; node d -f; node a -f; node b -f; '
     'focus b; is_ b visible True; node a -t tiled; row a 0 640, b 640 640, (c 1280 640), (d 1920 640)'),
    ('a column comes from the next monitor', 'ipc config animation.profile slow; ipc monitor -f HEADLESS-2; open a; open b; ipc monitor -f HEADLESS-1; open c; '
     'node b -f; node c -v east; focus c; is_ c visible True; still; ipc config animation.profile none; xs c 1280, a 1920, b 2560'),
    ('a floating window does not move the row, and its column comes back', 'open a; open b; open c; node a -t floating; is_ a visible True; '
     'row b 0 640, c 640 640; node a -t tiled; row (a -640 640), b 0 640, c 640 640; node a -f; row a 0 640, b 640 640, (c 1280 640)'),
    ('a floating window takes its cell along, and two halves of a column are columns', 'ipc subspace -l tree; open a; open c; node c -D a south; open b; '
     'node b -D a east; ipc subspace -l columns; node c -t floating; row a 0 320, b 320 320; node c -w two; row a 0 640, b 640 640; '
     'node c -w one; row a 0 640, b 640 640'),
    ('also when it goes to the next monitor by its place', 'ipc subspace -l tree; open a; open c; node c -D a south; open b; '
     'node b -D a east; ipc subspace -l columns; node c -t floating; row a 0 320, b 320 320; node c -v 1280 0; row a 0 640, b 640 640'),
    ('a change of the layout loses nothing', 'open a; open b; open c; node b -r 0.7; ipc subspace -l tree; layout tree; '
     'ipc subspace -l columns; layout columns; widths a 640, b 896, c 640; ipc subspace -l next; layout monocle; ipc subspace -l next; layout columns'),
    ('a window that opens behind the focus does not move the row', 'ipc subspace -f side; open a; open b; open c; node a -f; '
     'ipc subspace -f one; open d; ipc rule -a e workspace=side; open e; focus d; ipc monitor -f HEADLESS-2; ipc subspace -f side; focus a; '
     'row a 1280 640, e 1920 640, (b 2560 640), (c 3200 640)'),
    ('to another workspace and back', 'open a; open b; open c; node c -w two; row a 0 640, b 640 640; ipc subspace -f two; '
     'box c 0 0 640 720; node c -w one; ipc subspace -f one; node c -f; row (a -640 640), b 0 640, c 640 640'),
    ('the monitor of the row goes and comes back', 'ipc subspace -f side; open a; open b; open c; node c -r 0.4; node a -f; '
     'monitors SIGHUP 1; monitors SIGUSR2 2; ipc subspace -f side; xs a 1280, b 1920, c 2560'),
    # The letters and the preview of a column that is out of view stand at the edge where it is.
    ('a move with two keys to a column out of view', 'open a; open b; open c; node b --pick-place west; chord edge h=0,0,192,720 j=0,528,640,192 '
     'k=0,0,640,192 space=192,192,256,336; key 35; chord -; row b 0 640, a 640 640, (c 1280 640)'),
    ('a column out of view can be hidden', 'open a; open b; open c; node a -f; node c -g minimized=on; is_ c visible False; node b -r 0.6; is_ c visible False; '
     'ipc rule -a d minimized=on; open d; is_ d visible False; focus a; node a -r 0.6; is_ d visible False; node c -f; is_ c visible True'),
    ('a column comes back while it still moves out of view', 'open a; open b; open c; ipc config animation.profile slow; node b -v west; node b -f; focus b; '
     'is_ b visible True; node c -f; node b -t pseudo_tiled; node b -f; is_ b visible True; node b -t tiled; ipc config animation.profile none; still; row b 0 640, a 640 640, (c 1280 640)'),
    ('a column is hidden while it moves out of view', 'open a; open b; open c; node a -f; ipc config animation.profile slow; node c -f; node a -g minimized=on; '
     'still; is_ a visible False; ipc config animation.profile none; row (a -640 640), b 0 640, c 640 640'),
    ('a hidden window keeps its place in the row', 'open a; open b; open c; node b -g minimized=on; row (a -640 640), (b 0 640), c 640 640; '
     'node b -f; row (a -640 640), b 0 640, c 640 640'),
]
# a is 640 wide and has the focus. b is 896 wide, so its right end lies in the layout on the other monitor. n is alone there.
WIDE = 'open a; open b; node b -r 0.7; node a -f; ipc subspace -f side; open n; ipc subspace -f one; node a -f; rest; row a 0 640, b 640 896'
POINTER = [
    ('a hover gives the focus and moves nothing', f'{WIDE}; ipc config focus_follows_pointer true; move 300 300; move 900 300; focus b; '
     'row a 0 640, b 640 896; move 300 300; focus a; row a 0 640, b 640 896; move 900 300; focus b; key 30; row a 0 640, b 640 896'),
    ('a click brings it in view, and is one click', f'{WIDE}; move 300 300; move 900 300; forget; press; row a -256 640, b 384 896; release; '
     'heard w press b; heard w release b; heard w motion b 508 294'),
    ('a click after a hover too', f'{WIDE}; ipc config focus_follows_pointer true; move 300 300; move 900 300; focus b; row a 0 640, b 640 896; '
     'press; release; row a -256 640, b 384 896'),
    ('a command after a hover too', f'{WIDE}; ipc config focus_follows_pointer true; move 300 300; move 900 300; focus b; node b -f; '
     'row a -256 640, b 384 896'),
    ('over the edge is the window of the next monitor', f'{WIDE}; node b -f; node a -f; move 1300 300; press; release; heard w press n; focus n; row n 1280 640'),
    ('its menu opens on its own monitor', f'{WIDE}; w: popup menu b 600 100 200 60 slides; heard w mapped menu; move 1100 130; '
     'heard w enter menu 20 24'),
    ('a resize on the other monitor leaves the row, and the focus brings its column in', f'{WIDE}; ipc subspace -f side; open m; ipc subspace -f one; node a -f; '
     'ipc config focus_follows_pointer true; move 300 300; move 900 300; focus b; row a 0 640, b 640 896; node n -z right -100 0; box m 1820 0 640 720; row a 0 640, b 640 896; '
     'node b -f; row a -256 640, b 384 896'),
    ('a drag of an edge changes the column at its left', f'{WIDE}; ipc config pointer.right_drag resize_side; hand: modifiers 64; move 600 300; press 273; '
     'move 500 300; row a 0 540, b 540 896; move 560 300; release 273; hand: modifiers 0; row a 0 600, b 600 896'),
]
# The same with X11 windows. X has no edges: there p lies over q, and q over p.
X_WIDE = 'x: open a; x: open p; node p -r 0.7; node a -f; ipc subspace -f side; x: open q; x: open z; node q -r 0.7; node z -f; ipc subspace -f one; node a -f; '
X11 = [
    ('a click goes to the window that shows', f'{X_WIDE} row a 0 640, p 640 896; in_x a 0, p 640, q 1024, z 1920; move 1300 300; press; release; '
     'gets q; move 200 300; press; release; gets a; row a 0 640, p 640 896; move 1100 300; press; release; gets p; row a -256 640, p 384 896; '
     'in_x a -256, p 384, q 1280, z 2176'),
    ('also when the pointer goes from one to the other', f'{X_WIDE} move 1270 300; move 1290 300; press; release; gets q; ipc subspace -f side; node z -f; '
     'ipc subspace -f one; node a -f; move 1290 300; move 1270 300; press; release; gets p; move 1290 300; press; release; gets q'),
    ('a click that waits for X', f'{X_WIDE} move 1300 300; late .3; node a -s p; node p -f; node a -f; press; release; gets q'),
]
# `small`: the cards of the windows on the small workspace, each with its x, its y and its width in thousandths of it.
OVERVIEW = [
    ('a small workspace shows the whole row', 'open a; open b; open c; row (a -640 640), b 0 640, c 640 640; ipc overview open; '
     'small a 0 167 333, b 333 167 333, c 667 167 333; ipc overview close; row (a -640 640), b 0 640, c 640 640'),
    ('also one that is not shown, and a new window there', 'open a; open b; open c; node a -r 1; ipc subspace -f two; open z; ipc overview open; '
     'small a 0 250 500, b 500 250 250, c 750 250 250; node z -w one; small a 0 300 400, b 400 300 200, c 600 300 200, z 800 300 200; '
     'node z -w two; small a 0 250 500, b 500 250 250, c 750 250 250; ipc overview close'),
    ('a row that is not wider is as it is', 'open a; open b; node b -r 0.25; ipc overview open; small a 0 0 500, b 500 0 250; ipc overview close'),
    ('a click on a column out of view', 'open a; open b; open c; ipc overview open; settle; still; click a; focus a; row a 0 640, b 640 640, (c 1280 640)'),
]
# `fingers`: so far to the left since the start, at that time in ms. `seam`: two columns meet at this place in the picture.
FOUR = 'open a; open b; open c; open d; node a -f; row a 0 640, b 640 640, (c 1280 640), (d 1920 640); begin'
SWIPE = [
    ('the row follows the fingers and stops at a column', f'{FOUR}; fingers 300 300; fingers 500 900; seam 140; seam 780; grey 1264; '
     'row a 0 640, b 640 640, (c 1280 640), (d 1920 640); focus a; fake swipe end 1200; focus c; row (a -640 640), b 0 640, c 640 640, (d 1280 640); seam 640'),
    ('less than half of a column', f'{FOUR}; fingers 100 300; fingers 250 900; seam 390; fake swipe end 1200; focus a; '
     'row a 0 640, b 640 640, (c 1280 640), (d 1920 640); seam 640'),
    ('over two columns', f'{FOUR}; fingers 1000 900; seam 280; fake swipe end 1200; focus d; row (a -1280 640), (b -640 640), c 0 640, d 640 640'),
    ('past the end of the row', f'{FOUR}; fingers 2000 900; fake swipe end 1200; focus d; row (a -1280 640), (b -640 640), c 0 640, d 640 640'),
    ('short and fast', f'{FOUR}; fingers 40 20; fingers 90 40; fake swipe end 45; focus c; row (a -640 640), b 0 640, c 640 640, (d 1280 640)'),
    ('fast, and then a rest', f'{FOUR}; fingers 40 20; fingers 90 40; fake swipe end 400; focus a; row a 0 640, b 640 640, (c 1280 640), (d 1920 640)'),
    ('back', f'{FOUR}; node d -f; begin; fingers -500 900; seam 500; fake swipe end 1200; focus b; row (a -640 640), b 0 640, c 640 640, (d 1280 640)'),
    ('forth and back over the start', f'{FOUR}; fingers 500 500; fingers -900 1500; fake swipe end 1800; focus a; row a 0 640, b 640 640, (c 1280 640), (d 1920 640)'),
    ('at the end of the row the workspace moves', 'open a; open b; open c; begin; fingers 900 900; fake swipe end 1200; on two'),
    ('also of a short one, on both sides', 'ipc subspace -f two; open z; begin; fingers -900 900; fake swipe end 1200; on one; begin; '
     'fingers 900 900; fake swipe end 1200; on two'),
    ('a fullscreen window is in front', f'{FOUR}; fake swipe end 10; node a -t fullscreen; begin; fingers 900 900; fake swipe end 1200; on two'),
    ('a floating window stays', f'{FOUR}; fake swipe end 10; open f fixed; begin; fingers 500 900; seam 140; box f 534 279 212 162; '
     'fake swipe end 1200; focus c; row (a -640 640), b 0 640, c 640 640, (d 1280 640)'),
    ('a window opens and one closes', f'{FOUR}; fingers 500 900; open e; close d; fingers 510 1000; fake swipe end 1200; focus b; '
     'row (a -640 640), e 0 640, b 640 640, (c 1280 640)'),
    ('all windows close', f'{FOUR}; fingers 500 900; close a; close b; close c; close d; fingers 510 1000; fake swipe end 1200; on one'),
    ('a hidden window stays hidden', 'open a; open b; open d; ipc rule -a c x11_popup_focus=off; open c; node c -D d south; node d -f; node b -f; node d -g minimized=on; node a -f; begin; '
     'fingers 600 900; fake swipe end 1200; focus c; is_ d visible False'),
    ('another layout', f'{FOUR}; fingers 500 900; ipc subspace -l tree; fingers 510 1000; fake swipe end 1200; focus a; layout tree; is_ d visible True'),
    ('the overview', f'{FOUR}; fingers 500 900; ipc overview open; fake swipe end 1200; ipc overview close; focus a; '
     'row a 0 640, b 640 640, (c 1280 640), (d 1920 640); seam 640'),
    ('the row on the second monitor', 'ipc subspace -f side; open a; open b; open c; begin; fingers -500 900; fake swipe end 1200; focus a; '
     'row a 1280 640, b 1920 640, (c 2560 640)'),
]


class Row(Stage):
    border = 6

    def __init__(self, *args):
        super().__init__(*args)
        self.watch_glass()

    def __enter__(self):
        super().__enter__()
        self.start('w', 'pointer')
        self.named['hand'] = self.hand
        return self

    def open(self, name, *how):
        """All windows are of one client."""
        self.named['w']('open', name, *how)
        self.wait(lambda: name in self.windows(), name)

    def close(self, name, client='w'):
        self.named[client]('close', name)
        self.wait(lambda: name not in self.windows(), f'the end of {name}')

    def shape(self, *keys):
        windows = sorted(self.windows().items(), key=lambda item: (item[1]['box']['x'], item[1]['box']['y']))
        return [(name, *(w['box'][key] for key in keys), w['visible']) for name, w in windows
                if w['kind'] == 'tiled' and w['subspace']['id'] == self.stream.focus['subspace']]

    def compare(self, keys, want, **where):
        want = ' '.join(want)

        def got():
            texts = [(' '.join(map(str, part[:-1])), part[-1]) for part in self.shape(*keys, **where)]
            return ', '.join(f'({text})' if not visible and '(' in want else text for text, visible in texts)
        first = got()
        if '(' not in want or first.replace('(', '').replace(')', '') != want.replace('(', '').replace(')', ''):
            assert first == want, f'the row is {first}, not {want}'
        self.until(lambda: got() == want, lambda: f'the row is {got()}, not {want}')  # a column goes out with the others

    def row(self, *want, **where):
        self.compare(('x', 'width'), want, **where)
        assert '(' in ' '.join(want) or all(part[-1] for part in self.shape(**where)), self.shape(**where)

    def widths(self, *want):
        got = ', '.join(f'{name} {w}' for name, w, _ in self.shape('width'))
        assert got == ' '.join(want), f'the widths are {got}'

    def xs(self, *want):
        got = ', '.join(f'{name} {x}' for name, x, _ in self.shape('x'))
        assert got == ' '.join(want), f'the places are {got}'

    def chord(self, step, *keys):
        """What the stream says about the move with two keys: the step, and the box of each key that works."""
        def now():
            move = self.state().pick_place
            return (move and [move['step'], *(f"{k['key']}={','.join(map(str, k['box'].values()))}" for k in move['next'])]) or ['-']
        self.until(lambda: now() == [step, *keys], lambda: f'{step} {keys}, not {now()}')

    def layout(self, want):
        got = next(s['layout'] for s in self.state().subspaces.values() if s['id'] == self.state().focus['subspace'])
        assert got == want, f'the layout is {got}, not {want}'

    def focus(self, name):
        self.wait(lambda: str(self.focused()) == name, lambda: f'the focus on {name}, not on {self.focused()}')

    def late(self, seconds):
        """X does nothing for this time."""
        self.x('stop')
        threading.Timer(float(seconds), self.x, ('go',)).start()

    def in_x(self, *want):
        """Where the windows are for X: there their menus open."""
        def places():
            self.named['x'].events.clear()
            self.named['x']('stack')
            boxes = [event.split() for event in self.named['x'].events if event.startswith('stack ')]
            return ', '.join(f'{name} {int(x) - self.border}' for _, name, x, *_ in sorted(boxes, key=lambda box: int(box[2])))
        self.until(lambda: places() == ' '.join(want), lambda: f'X to have {want}, not {places()}')

    def small(self, *want):
        def now():
            state = self.state()
            box = next(p['box'] for id, p in state.thumbnails.items() if state.subspaces[id]['name'] == 'one')
            cards = {state.windows[id]['app_id']: card['box'] for id, card in state.cards.items() if state.subspaces[str(state.windows[id]['subspace'])]['name'] == 'one'}
            return {name: ((c['x'] - box['x']) / box['width'], (c['y'] - box['y']) / box['height'], c['width'] / box['width']) for name, c in cards.items()}
        places = {name: [int(n) / 1000 for n in numbers] for name, *numbers in (part.split() for part in ' '.join(want).split(', '))}
        self.until(lambda: now().keys() == places.keys() and all(abs(a - b) < .015 for name in places for a, b in zip(now()[name], places[name])),
                   lambda: f'{places}, not {now()}')

    def click(self, name):
        """On the card of the window."""
        state = self.state()
        box = next(card['box'] for id, card in state.cards.items() if state.windows[id]['app_id'] == name)
        self.do(f"move {box['x'] + box['width'] // 2} {box['y'] + box['height'] // 2}; press; release")

    def begin(self):
        self.far = 0
        self.move(640, 710)
        self.fake('swipe', 'begin', 3)

    def fingers(self, far, ms):
        by, self.far = int(far) - self.far, int(far)
        self.fake('swipe', 'update', -by, 0, ms)

    def seams(self):
        """Where a column begins, but for the first."""
        width, _, pixels = self.capture(LEFT)
        line = pixels[width * 3 * 100:width * 3 * 101]
        # The border, and 2 pixels that the client leaves free.
        return [x + 8 for x in range(1, width) if line[x * 3] != 128 and line[x * 3 - 3] == 128]

    def seam(self, x):
        """The borders of two columns, and columns on both sides of it up to the edges."""
        seams = lambda: self.seams()  # noqa: E731
        self.until(lambda: int(x) in seams() and all((a - int(x)) % 640 == 0 for a in seams()), lambda: f'a seam at {x}, not at {seams()}')

    def grey(self, x):
        """A column that was out of view is here."""
        self.until(lambda: self.look(LEFT, x, 100, 8, 8) == '808080', f'a column at {x}')

    def on(self, name):
        def now():
            return self.state().subspaces[str(self.state().focus['subspace'])]['name']
        self.until(lambda: now() == name, lambda: f'the workspace {name}, not {now()}')

    def gets(self, name):
        """The press, and no other window."""
        def presses():
            self.poll()
            return [event.split()[1] for client in self.named.values() for event in client.events if event.startswith('press ')]
        got = self.wait(presses, 'a press')
        assert got == [name], f'the click goes to {got}, not to {name}'
        self.forget()

    def reset(self):
        for name in self.windows():
            self.close(name, 'x' if 'x' in self.named else 'w')
        self.do('ipc config focus_follows_pointer false; ipc rule -r all; ipc subspace -f two; ipc subspace -l columns; ipc subspace -f side; ipc subspace -l columns; '
                'ipc subspace -f one; ipc subspace -l columns; forget')


def table(stage, rows):
    wrong = []
    if rows is X11:
        stage.x11_display()
        stage.start('x', program='X11_TEST_CLIENT_BIN')
    for what, steps in rows:
        try:
            stage.do(steps)
        except AssertionError as error:
            wrong.append(f'{what}: {error}')
        except Exception as error:
            error.add_note(f'in the row: {what}')
            raise
        stage.reset()
    assert not wrong, '\n'.join(wrong)


def pictures(stage, *monitors):
    stage.still()
    return {name: stage.capture(name) for name in monitors}


def edges(stage, side):
    """A column over the edge ends there: its own monitor shows what it shows of a floating window at the same place, which has
    no limits, and the next monitor shows nothing of it."""
    wrong = []
    stage.do('ipc config corner.radius 24; ipc config inner_gap 80; ipc config shadow.enabled true; '
             'ipc config shadow.blur_sigma 6; ipc config blur.enabled true; ipc config blur.tiled_backdrop exact')
    stage.do('ipc rule -a * opacity=0.8')
    for scale, turn, tilt in (('1', 'normal', 0), ('1.25', 'normal', 0), ('1.5', '90', 0), ('1.7', 'flipped-270', 0), ('1.3', '180', 0), ('1', 'normal', 2)):
        for monitor in LEFT, RIGHT:
            stage.ipc('monitor', monitor, '--scale', scale, '--transform', turn)
            stage.ipc('config', '-m', monitor, 'tilt', tilt)
        for own, other, space, focus in {'left': [(RIGHT, LEFT, 'side', 'last')], 'right': [(LEFT, RIGHT, 'one', 'first')]}[side]:
            what = f'scale {scale}, {turn}, tilt {tilt}, a row on {own}'
            stage.do(f'ipc subspace -f {space}')
            empty = pictures(stage, LEFT, RIGHT)[other]
            # When a column floats, the others must stay: at the left a short row does, at the right one with a hidden column.
            stage.do(('open far; node far -g minimized=on; ' if focus == 'last' else '') +
                     f'open first; open last; node {focus} -r 0.7; node {focus} -f')
            over = 'last' if focus == 'first' else 'first'
            # The client draws widths in steps of 8.
            stage.node(over, '-z', 'right', -((stage.windows()[over]['box']['width'] - 12) % 8), 0)
            box = stage.windows()[over]['box']
            cut = pictures(stage, LEFT, RIGHT)
            stage.node(over, '-t', 'floating')
            stage.rest()
            now = stage.windows()[over]['box']
            stage.node(over, '-z', 'right', box['width'] - now['width'], 0)
            stage.node(over, '-z', 'bottom', 0, box['height'] - now['height'])
            stage.rest()
            now = stage.windows()[over]['box']
            stage.node(over, '-v', box['x'] - now['x'], box['y'] - now['y'])
            stage.node(focus, '-f')
            stage.box(over, *box.values())
            free = pictures(stage, LEFT, RIGHT)
            if changed(free[other], empty)[2] == 0:
                wrong.append(f'{what}: the floating window does not reach the next monitor')
            if any(changed(cut[other], empty)):
                wrong.append(f'{what}: the next monitor shows the column at {changed(cut[other], empty)}')
            # No tile reaches the last pixels when the scale does not divide the monitor.
            if min(changed(cut[own], free[own])[2:]) > 1:
                wrong.append(f'{what}: it differs from a floating window at {changed(cut[own], free[own])}')
            stage.do('close first; close last' + '; close far' * (focus == 'last'))
    assert not wrong, '\n'.join(wrong)


def private(stage):
    """A private column over the edge is on its own monitor alone, and in no picture of either. A menu of it can reach over the
    edge, and is in no picture of the next monitor."""
    grey, white, black = '808080', 'ffffff', '000000'
    stage.x11_display()
    stage.start('x', program='X11_TEST_CLIENT_BIN')
    stage.do('ipc monitor -f HEADLESS-2')
    stage.start('right')('layer', 'right', 'background', '0')
    stage.do('ipc subspace -f one')
    stage.start('left')('layer', 'left', 'background', '0')
    inside, beside, beyond, menu = (1100, 300, 100, 40), (1240, 300, 34, 40), (0, 300, 200, 40), (20, 110, 40, 30)
    for rule, hidden in ('hide', grey), ('black', black):
        stage.do(f'ipc rule -a p private={rule}; x: open a; x: open p; node p -r 0.7; node a -f; row a 0 640, p 640 896')
        for monitor, area, picture, glass in ((LEFT, inside, hidden, white), (LEFT, beside, hidden, white), (RIGHT, beyond, grey, None)):
            stage.until(lambda: glass in (None, stage.shown(monitor, *area)), lambda: f'{rule}: {area} of {monitor} is {stage.shown(monitor, *area)}')
            got = stage.look(monitor, *area)
            assert got == picture, f'{rule}: {area} in a picture of {monitor} is {got}, not {picture}'
        stage.do('x: close p; x: close a; ipc rule -r all')
        stage.wait(lambda: not stage.windows(), 'the end of the windows')
        # The next monitor is black without its background, and the menu is grey.
        stage.do('right: close right; open a; open p; node p -r 0.7; node a -f; w: popup menu p 600 100 200 60')
        stage.until(lambda: stage.look(RIGHT, *menu) == grey, 'the menu over the edge')
        stage.do(f'ipc rule -a p private={rule}')
        got = stage.look(RIGHT, *menu)
        assert got == black, f'{rule}: the menu in a picture of {RIGHT} is {got}'
        # The layer comes to the monitor with the focus.
        stage.do('w: close menu; close p; close a; ipc rule -r all; ipc monitor -f HEADLESS-2; right: layer right background 0; ipc monitor -f HEADLESS-1')


def overview(stage):
    table(stage, OVERVIEW)
    # On its way a column shows on no other monitor, also not one that hangs over the edge.
    stage.do('ipc config animation.profile default; ipc config overview.animation slow; ipc config overview.dim_color #000000FF')
    wrong = []
    for style in 'workspaces', 'windows':
        stage.do('open a; open b; open c; node b -f; node b -r 0.7; node a -f; still; row a 0 640, b 640 896, (c 1536 640)')
        for way in ('open', '--style', style), ('close',):
            stage.ipc('overview', *way)
            end, seen = time.monotonic() + 1.4, []
            while time.monotonic() < end:
                seen.append(pixels_of(stage.capture(RIGHT), '808080'))
            if any(seen):
                wrong.append(f'{style}, {way[0]}: pixels of a window on the next monitor: {seen}')
            stage.still()
        stage.reset()
    assert not wrong, '\n'.join(wrong)


def swipe(stage):
    table(stage, SWIPE)
    # The row goes on from where the fingers let go, and nothing of it is on the next monitor.
    for _ in range(4):  # on a busy machine the way can be over before the second picture
        stage.do(f'{FOUR}; ipc config animation.profile slow; fingers 500 900')
        stage.seam(140)
        seen = [pixels_of(stage.capture(RIGHT), '808080')]
        stage.do('fake swipe end 1200')
        places, end = [140], time.monotonic() + 1.5
        while time.monotonic() < end:
            places += [min(stage.seams()) % 640]
            seen.append(pixels_of(stage.capture(RIGHT), '808080'))
        stage.still()
        places += [min(stage.seams()) % 640]
        assert places == sorted(places, reverse=True) and places[-1] == 0, f'the places of the row: {places}'
        assert not any(seen), f'pixels of a column on the next monitor: {seen}'
        stage.reset()
        if len({*places}) > 2:
            break
    else:
        raise AssertionError(f'the row jumps: {places}')


def menus(stage):
    """A menu goes with its column. While the row moves it ends at the edge of its monitor, and at rest it can lie over it."""
    wrong = []
    stage.do('open a; open b; open c; node b -r 0.7; node c -r 0.7; node a -f; w: popup menu c 100 80 80 60; w: popup low b 600 100 200 60; settle')
    for what, steps in (('a key', 'node c -f'), ('back', 'node a -f'), ('the fingers', 'begin; fingers 700 900'), ('their release', 'fake swipe end 1200')):
        stage.do('still; ipc config animation.profile slow')
        start, seen = time.monotonic(), []
        stage.do(steps)
        while True:
            seen.append(pixels_of(stage.capture(RIGHT), '808080'))
            if time.monotonic() > start + 1.1:  # the way takes 1.2 s, so this picture can be of its end
                break
        stage.still()
        rest = pixels_of(stage.capture(RIGHT), '808080')
        # The menu of b lies over the edge while a has the focus. The first picture can be of the time before.
        if any(seen[1:-1]) or bool(rest) != (what == 'back'):
            wrong.append(f'{what}: pixels of a menu on the next monitor: {seen}, and at rest {rest}')
    # One that has to slide at the edge, and its client answers late: the row is at rest before the menu is at its new place
    stage.do('w: close low; w: close menu; node c -f; still; w: popup late b 600 100 200 60 slides; still')
    client = stage.named['w'].process
    os.kill(client.pid, signal.SIGSTOP)
    stage.do('node a -f; still')
    over = pixels_of(stage.capture(RIGHT), '808080')
    os.kill(client.pid, signal.SIGCONT)
    stage.still()
    after = pixels_of(stage.capture(RIGHT), '808080')
    if over or after:
        wrong.append(f'a late client: pixels of a menu on the next monitor: {over} before its answer, {after} after it')
    assert not wrong, '\n'.join(wrong)


def leaves(stage):
    """A column that is no column any more comes to its new place, and does not cross the next monitor for it."""
    wrong = []
    for steps in ('ipc subspace -l tree', 'node b -r 1; ipc subspace -l tree', 'ipc subspace -l monocle', 'ipc config layout.default tree',
                  'node c -t floating', 'node c -t fullscreen', 'ipc subspace -l tree; node c -v west'):
        stage.do('open a; open b; open c; node b -r 0.7; node a -f; still; ipc config animation.profile slow')
        stage.do(steps)
        end, seen = time.monotonic() + 1.4, []
        while time.monotonic() < end:
            seen.append(pixels_of(stage.capture(RIGHT), '808080'))
        if any(seen):
            wrong.append(f'{steps}: pixels of a column on the next monitor: {seen}')
        stage.do('ipc config animation.profile none; ipc config layout.default columns; ipc subspace -l columns; close a; close b; close c')
    # At rest a floating window can lie over the edge.
    stage.do('open a; open b; node b -t floating; node b -v 500 0; node b -t tiled; open c; node a -f; still; ipc config animation.profile slow; node b -t floating; still')
    assert pixels_of(stage.capture(RIGHT), '808080'), 'a floating window over the edge is still cut'
    assert not wrong, '\n'.join(wrong)
    stage.reset()


def side_by_side(stage):
    """Two subspaces of one workspace on one monitor: each row ends where the other one begins."""
    stage.do('ipc config corner.radius 24; ipc config shadow.enabled true; ipc config shadow.blur_sigma 6; ipc subspace -f pair; open a; '
             'ipc monitor -f HEADLESS-2; ipc subspace -f pair; open d; monitors SIGHUP 1')
    wrong = []
    for scale in '1', '1.25', '1.5':
        stage.ipc('monitor', LEFT, '--scale', scale)
        stage.do('node a -f; open b; node a -r 0.7; node a -f; node d -f; open c; node c -v west; node d -r 0.7; node d -f')
        boxes = {name: w['box'] for name, w in stage.windows().items()}
        half = boxes['a']['x'] * 2 + next(m['box']['width'] for m in stage.state().monitors.values() if m['connector'] == LEFT) // 2
        assert boxes['b']['x'] < half - 40 and boxes['b']['x'] + boxes['b']['width'] > half + 40, (scale, boxes)
        assert boxes['c']['x'] < half - 40 and boxes['c']['x'] + boxes['c']['width'] > half + 40, (scale, boxes)
        both = pictures(stage, LEFT)
        stage.do('close b')
        no_b = pictures(stage, LEFT)
        stage.do('close c')
        no_c = pictures(stage, LEFT)
        edge = half * float(scale)
        x, _, w, _ = changed(both[LEFT], no_b[LEFT])
        if x + w > edge + 1:
            wrong.append(f'scale {scale}: the column b at the left reaches to {x + w}, and the edge is at {edge}')
        x, *_ = changed(no_b[LEFT], no_c[LEFT])
        if x < edge - 1:
            wrong.append(f'scale {scale}: the column c at the right begins at {x}, and the edge is at {edge}')
    assert not wrong, '\n'.join(wrong)


if __name__ == '__main__':
    with Row(CONFIG) as stage:
        {'commands': lambda: table(stage, COMMANDS), 'pointer': lambda: table(stage, POINTER), 'x11': lambda: table(stage, X11),
         'private': lambda: private(stage), 'side_by_side': lambda: side_by_side(stage), 'overview': lambda: overview(stage), 'swipe': lambda: swipe(stage), 'menus': lambda: menus(stage), 'leaves': lambda: leaves(stage),
         'edge': lambda: edges(stage, sys.argv[2])}[sys.argv[1]]()
