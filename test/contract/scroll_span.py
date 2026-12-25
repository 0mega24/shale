#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The layout columns with layout.span: one row of columns goes over the monitors of its workspace.

scroll_span.py commands|pointer|swipe|change|overview|stream|edge|scale|private"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scroll_layout  # noqa: E402
from scroll_layout import LEFT, RIGHT, Row, pictures  # noqa: E402
from session import changed  # noqa: E402
from stream import Stream  # noqa: E402
from wire import Wire  # noqa: E402

CONFIG = scroll_layout.CONFIG + '''config{["layout.span"] = true}
workspace("ends", {"HEADLESS-1"}, {"HEADLESS-2"})
workspace("dock", {"HEADLESS-1"}, {"HEADLESS-9", "HEADLESS-2"})
workspace("quay", {"HEADLESS-1"}, {"HEADLESS-9", "HEADLESS-2"})
animation("crawl", {show = {duration_ms = 100000000, curve = "linear"}, hide = {duration_ms = 0}})
'''
# Both monitors are 1280 wide, and the second one begins at 1280. A window in brackets is out of view.
FOUR = 'open a; open b; open c; open d; row a 0 640, b 640 640, c 1280 640, d 1920 640'
FIVE = f'{FOUR}; open e; row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640'
# The first monitor of the second part was never here, and its other one is away.
ALONE = (f'ipc subspace -f dock; ipc workspace -a dock; ipc subspace -l columns; open a; open b; ipc monitor -f {RIGHT}; open c; open d; '
         f'ipc monitor -f {LEFT}; ipc subspace -f quay; ipc workspace -a quay; ipc subspace -l columns; open p; open q; ipc monitor -f {RIGHT}; open r; open t; '
         'monitors SIGHUP 1; node t -f; row_of quay (p -1280 640), (q -640 640), r 0 640, t 640 640')
COMMANDS = [
    ('the row goes on over the next monitor', f'{FIVE}; node a -f; row a 0 640, b 640 640, c 1280 640, d 1920 640, (e 2560 640)'),
    ('the focus goes along the row over both, and further', f'{FIVE}; node -f west; focus d; node -f west; focus c; node -f west; focus b; '
     'node -f west; focus a; row a 0 640, b 640 640, c 1280 640, d 1920 640, (e 2560 640); node -f east; node -f east; node -f east; focus d; '
     'node -f east; focus e; row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640'),
    ('a window moves over the edge', f'{FOUR}; node b -f; node b -v east; row a 0 640, c 640 640, b 1280 640, d 1920 640; focus b; '
     'node b -v west; row a 0 640, b 640 640, c 1280 640, d 1920 640'),
    ('the second monitor shows another workspace, and comes back', f'{FIVE}; node c -f; ipc subspace -f side; row_of pair (a -640 640), b 0 640, c 640 640, (d 1280 640), (e 1920 640); '
     'ipc subspace -f pair; row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640'),
    ('a swap puts a window where only the other monitor shows it', f'move 640 710; ipc subspace -f side; open s; ipc subspace -s {RIGHT}/pair; focus s; row_of pair s 0 640; seen {LEFT} 0-640; seen {RIGHT}'),
    ('fullscreen covers the monitor of the column', f'{FOUR}; node d -t fullscreen; box d 1280 0 1280 720; is_ a visible True; node d -t tiled; '
     'row a 0 640, b 640 640, c 1280 640, d 1920 640'),
    ('a floating window stays on its monitor', f'{FOUR}; node d -t floating; is_ d visible True; row a 0 640, b 640 640, c 1280 640; node d -t tiled; '
     'row a 0 640, b 640 640, c 1280 640, d 1920 640'),
    ('the second monitor goes and comes back', f'{FIVE}; node b -f; monitors SIGHUP 1; row (a -640 640), b 0 640, c 640 640, (d 1280 640), (e 1920 640); '
     'monitors SIGUSR2 2; ipc subspace -f pair; row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640'),
    ('another height breaks it, and the same height joins it again', f'{FIVE}; ipc monitor {RIGHT} --scale 1.25; focus e; row (a -1920 640), (b -1280 640), (c -640 640), d 0 640, e 640 640; '
     f'ipc monitor {RIGHT} --scale 1; focus e; row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640'),
    ('another layout, and back', f'{FIVE}; ipc subspace -l tree; ipc subspace -l columns; row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640'),
    ('so does a column over the bezel, which ends at its monitor then', f'open a; open b; node b -r 0.7; node a -f; row a 0 640, b 640 896; is_ b visible True; '
     f'ipc monitor {RIGHT} --scale 1.25; row a 0 640, b 640 896; is_ b visible True; empty {RIGHT}; node b -f; row a -256 640, b 384 896; node a -f; '
     f'ipc monitor {RIGHT} --scale 1; row a 0 640, b 640 896'),
    ('a fullscreen window goes along when the row breaks', f'{FOUR}; node d -t fullscreen; box d 1280 0 1280 720; ipc subspace -l tree; focus d; box d 0 0 1280 720; '
     f'ipc subspace -l columns; node d -t tiled; row a 0 640, b 640 640, c 1280 640, d 1920 640'),
    ('a new gap and a dialog leave it where it is', 'open a; open b; open c; node a -r 0.7; node b -r 0.7; node c -r 0.7; node a -f; node b -f; row a 384 896, b 1280 896, c 2176 896; '
     'ipc config outer_gap 7; ipc config outer_gap 0; row a 384 896, b 1280 896, c 2176 896; ipc rule -a d state=floating; open d; is_ d kind floating; row a 384 896, b 1280 896, c 2176 896; '
     'close d; focus b; row a 384 896, b 1280 896, c 2176 896; ipc rule -r all'),
    ('the focus brings a column in view whose first monitor was never here and whose second one is away', 'ipc subspace -f dock; ipc workspace -a dock; ipc subspace -l columns; '
     f'open a; open b; ipc monitor -f {RIGHT}; open c; open d; monitors SIGHUP 1; node a -f; row a 0 640, b 640 640, (c 1280 640), (d 1920 640); node d -f; focus d; row (a -1280 640), (b -640 640), c 0 640, d 640 640; '
     'monitors SIGUSR2 2; is_ d visible True'),
    ('a column goes there from the same part of another workspace', f'{ALONE}; node r -f; beside r c; row_of quay (p -1280 640), (q -640 640), r 0 640, c 640 640, (t 1280 640)'),
    ('a changed gap is there at once', f'{ALONE}; ipc config outer_gap 20; ipc config outer_gap 0; row_of quay (p -1280 640), (q -640 640), r 0 640, t 640 640'),
    ('a floating window whose monitor is away is seen in fullscreen', 'ipc subspace -f ends; ipc workspace -a ends; open a; open b; open c; node c -t floating; '
     'monitors SIGHUP 1; node c -t fullscreen; focus c; box c 0 0 1280 720; is_ c visible True; node c -t floating; monitors SIGUSR2 2; is_ c visible True'),
    ('a panel has the keyboard, and the column with the focus goes to the next monitor', 'open a; open b; open c; node b -f; w: layer panel overlay 0 exclusive; still; '
     'ipc subspace --add-spacer west; w: close panel; focus b; row a 0 640, b 1280 640, c 1920 640'),
    ('a column out of view is hidden and shown', f'{FIVE}; is_ a visible False; node a -f; is_ a visible True; is_ e visible False'),
]
# b lies over the edge, with most of it on the left monitor.
OVER = 'open a; open b; node b -r 0.7; node a -f; rest; row a 0 640, b 640 896'
POINTER = [
    ('a click on the other half brings the column in view', f'{OVER}; move 1400 300; forget; press; release; heard w press b; focus b; row a -256 640, b 384 896'),
    ('a hover there gives the focus and moves nothing', f'{OVER}; ipc config focus_follows_pointer true; move 300 300; move 1400 300; focus b; row a 0 640, b 640 896'),
    ('a drag to another column, on the next monitor too', f'{FOUR}; hand: modifiers 64; move 300 300; press; move 1300 300; release; hand: modifiers 0; '
     'row b 0 640, a 640 640, c 1280 640, d 1920 640'),
    ('the free end of the row is no place to drop on', 'open a; open b; open c; row a 0 640, b 640 640, c 1280 640; hand: modifiers 64; move 300 300; press; '
     'move 2300 300; release; hand: modifiers 0; row a 0 640, b 640 640, c 1280 640'),
    ('a move with two keys goes along the row', f'{FOUR}; node b --pick-place east; key 57; chord -; row a 0 640, c 640 640, b 1280 640, d 1920 640'),
    ('the workspace of the pointer is that of its monitor', f'{OVER}; node b -f; open c; node a -f; row a 0 640, b 640 896, c 1536 640; move 2000 300; press; release; focus c; '
     'ipc subspace -f side; row_of pair a 0 640, b 640 896, (c 1536 640)'),
]
SWIPE = [
    ('both monitors follow the fingers', f'{FIVE}; node a -f; begin; fingers 500 900; joint {LEFT} 140; joint {RIGHT} 140; row a 0 640, b 640 640, c 1280 640, d 1920 640, (e 2560 640); '
     'fake swipe end 1200; focus e; row (a -640 640), b 0 640, c 640 640, d 1280 640, e 1920 640'),
    ('back', f'{FIVE}; begin; fingers -500 900; joint {LEFT} 500; joint {RIGHT} 500; fake swipe end 1200; focus a; row a 0 640, b 640 640, c 1280 640, d 1920 640, (e 2560 640)'),
    ('at the end only the monitor of the focus changes its workspace', f'{FOUR}; node a -f; begin; fingers -900 900; fake swipe end 1200; on two; '
     'row_of pair (a 0 640), (b 640 640), c 1280 640, d 1920 640'),
    ('and back', f'{FOUR}; node a -f; ipc subspace -f two; begin; fingers 900 900; joint {LEFT} 1020; fake swipe end 1200; on pair; row a 0 640, b 640 640, c 1280 640, d 1920 640'),
]
# animation.workspace_change: the picture takes 100000 s. `seen`: the columns on a monitor, from its left edge. s and t are on other workspaces.
HALF, REST = 'fake clock 50000; still', 'fake clock 100001'
ALL = f'seen {LEFT} 0-640 640-1280; seen {RIGHT} 0-640 640-1280'
OTHERS = f'move 640 710; ipc subspace -f side; open s; ipc subspace -f two; open t; ipc subspace -f pair; {FIVE}'
SLIDE, FADE = (f'ipc config animation.profile crawl; ipc config animation.workspace_change {effect}' for effect in ('slide', 'fade'))
CHANGE = [
    ('the part on the right slides out and in', f'{OTHERS}; {SLIDE}; ipc subspace -f side; {HALF}; seen {LEFT} 0-640 640-1280; seen {RIGHT} 640-1280; '
     f'{REST}; seen {LEFT} 0-640 640-1280; seen {RIGHT} 0-640; is_ d visible False; ipc subspace -f pair; {HALF}; seen {LEFT} 0-640 640-1280; seen {RIGHT} 640-1280; {REST}; {ALL}'),
    ('and the one on the left', f'{OTHERS}; node b -f; {SLIDE}; ipc subspace -f two; {HALF}; seen {LEFT} 640-1280; seen {RIGHT} 0-640 640-1280; '
     f'{REST}; seen {LEFT} 0-640; seen {RIGHT} 0-640 640-1280; ipc subspace -f pair; {HALF}; seen {LEFT} 640-1280; seen {RIGHT} 0-640 640-1280; {REST}; {ALL}'),
    ('both at once', f'{OTHERS}; ipc subspace -f side; ipc subspace -f two; {SLIDE}; ipc subspace -f pair; {HALF}; seen {LEFT} 640-1280; seen {RIGHT} 640-1280; {REST}; {ALL}'),
    ('a second key goes back', f'{OTHERS}; {SLIDE}; ipc subspace -f side; {HALF}; ipc subspace -f pair; seen {RIGHT} 640-1280; {REST}; {ALL}'),
    ('fullscreen', f'{OTHERS}; node e -t fullscreen; {SLIDE}; ipc subspace -f side; {HALF}; seen {LEFT} 0-640 640-1280; seen {RIGHT} 640-1280; '
     f'{REST}; seen {RIGHT} 0-640; is_ e visible False; ipc subspace -f pair; {REST}; seen {RIGHT} 0-1280; node e -t tiled'),
    ('the part on the right fades', f'{OTHERS}; {FADE}; ipc subspace -f side; fake clock 50000; tint {LEFT} 300 80; tint {RIGHT} 900 40; {REST}; tint {RIGHT} 900 0; '
     f'ipc subspace -f pair; fake clock 50000; tint {LEFT} 300 80; tint {RIGHT} 900 40; {REST}; {ALL}'),
]
# `card`: a window with its place and its width in thousandths of the workspace of that monitor.
OVERVIEW = [
    ('each window is on the card of its monitor', f'{FIVE}; ipc overview open; cards {LEFT} a 0 333, b 333 333, c 667 333; cards {RIGHT} d 0 500, e 500 500; ipc overview close'),
    ('one over the edge too', f'{OVER}; ipc overview open; cards {LEFT} a 0 417, b 417 583; cards {RIGHT}; ipc overview close'),
    ('what begins right of the bezel fits its card', f'open a; open b; open c; open d; node b -r 0.7; node a -f; row a 0 640, b 640 896, c 1536 640, d 2176 640; '
     f'ipc overview open; cards {LEFT} a 0 417, b 417 583; cards {RIGHT} c 0 500, d 500 500; ipc overview close'),
    ('and so does what begins left of it', f'open a; open b; open c; open d; node b -r 0.36; node a -f; row a 0 640, b 640 461, c 1101 640, d 1741 640; '
     f'ipc overview open; cards {LEFT} a 0 500, b 500 360; cards {RIGHT} c 0 500, d 500 500; ipc overview close'),
    ('fullscreen', f'{FOUR}; node d -t fullscreen; ipc overview open; cards {LEFT} a 0 500, b 500 500; ipc overview close; node d -t tiled'),
]

TOLD = [
    ('cnqf', ('node f -f; node f -t fullscreen; node n -f; node n -t fullscreen; node c -f; node n -f', 'n1:0F* c1:0 f2:1280F q2:2560-'),
     ('node n -t tiled', 'c1:-1280- n1:0* q2:1280 f2:1280F')),
    ('abc', ('ipc subspace -f side', 'a1:0 b1:1280- c1:2560-'), ('ipc subspace -f pair', 'a1:0 b2:1280* c2:2560-'),
     ('node c -f', 'a1:-1280- b1:0 c2:1280*'), ('ipc subspace -f one', 'a2:-1280- b2:0- c2:1280'), ('ipc subspace -f pair', 'a1:-1280- b1:0* c2:1280'),
     ('monitors SIGHUP 1', 'a1:-1280- b1:0* c1:1280-'), ('monitors SIGUSR2 2; ipc subspace -f pair', 'a1:-1280- b1:0* c2:1280')),
]
# The end of the row, and a focus that takes the row to another monitor.
ROW_TOLD = [
    *TOLD,
    ('cnx', (f'ipc monitor -f {RIGHT}; open f; node f -t floating; node f -t fullscreen; node x -f; node n -f; node n -t fullscreen; close x; node n -f', 'n1:0F* c1:0 f2:1280F'),
     ('node n -t tiled', 'c1:0 n2:1280 f2:1280F*')),
    ('qnc', ('ipc config columns.width 1; node q -r 0.6; open x; node x -w side; node c -f; node n -f; node q -f; node x -f; node x -w pair; ipc workspace -a pair', 'q1:-3328- n1:-2560- c1:-1280- x1:0'),
     ('node x -t floating', 'q1:-768- n1:0* x1:322 c2:1280')),
]


class Span(Row):
    def __enter__(self):
        super().__enter__()
        self.reset()
        return self

    def shape(self, *keys, workspace=None):
        state = self.state()
        name = workspace or state.subspaces[str(state.focus['subspace'])]['name']
        windows = sorted(self.windows().items(), key=lambda item: (item[1]['box']['x'], item[1]['box']['y']))
        return [(name_, *(w['box'][key] for key in keys), w['visible']) for name_, w in windows
                if w['kind'] == 'tiled' and state.subspaces[str(w['subspace']['id'])]['name'] == name]

    def row_of(self, workspace, *want):
        self.row(*want, workspace=workspace)

    def beside(self, name, moved):
        """The workspace can have several parts, so the id says which one."""
        self.node(moved, '-w', hex(self.windows()[name]['subspace']['id']))

    def joint(self, monitor, x):
        """Two columns meet at this place of the monitor, and 640 further."""
        def now():
            width, _, pixels = self.capture(monitor)
            line = pixels[width * 3 * 100:width * 3 * 101]
            return [x + 8 for x in range(1, width) if line[x * 3] != 128 and line[x * 3 - 3] == 128]
        self.until(lambda: {at for at in (int(x), int(x) + 640) if at < 1280} <= {*now()}, lambda: f'columns that meet at {x} of {monitor}, not at {now()}')

    def seen(self, monitor, *want):
        """All columns there. The border and 2 free pixels are at both sides, and the client draws in steps of 8."""
        want = [[int(end) for end in part.split('-')] for part in want]
        def now():
            width, _, pixels = self.capture(monitor)
            grey = [0, *(pixels[(width * 100 + x) * 3] == 128 for x in range(width)), 0]
            ends = [x for x in range(width + 1) if grey[x] != grey[x + 1]]
            return [*zip(ends[::2], ends[1::2])]
        self.until(lambda: len(now()) == len(want) and all(0 <= a - x <= 8 and 0 <= y - b <= 16 for (a, b), (x, y) in zip(now(), want)),
                   lambda: f'columns at {want} of {monitor}, not at {now()}')

    def tint(self, monitor, x, grey):
        self.until(lambda: abs(int(self.look(monitor, int(x), 340, 8, 8)[:2], 16) - int(grey, 16)) <= 2, lambda: f'{grey} at {x} of {monitor}')

    def empty(self, monitor):
        """One color: no part of a window is there."""
        self.until(lambda: len({*zip(*[iter(self.capture(monitor)[2])] * 3)}) == 1, f'no window on {monitor}')

    def cards(self, monitor, *want):
        def now():
            state = self.state()
            here = next(m for m in state.monitors.values() if m['connector'] == monitor)
            shown = next(s for s in state.subspaces.values() if s['monitor'] == here['id'] and s['shown'])
            box = state.thumbnails[str(shown['id'])]['box']
            found = {}
            for id, card in state.cards.items():
                if box['x'] <= card['box']['x'] < box['x'] + box['width']:
                    found[state.windows[id]['app_id']] = ((card['box']['x'] - box['x']) / box['width'], card['box']['width'] / box['width'])
            return found
        places = {name: [int(n) / 1000 for n in numbers] for name, *numbers in (part.split() for part in filter(None, ' '.join(want).split(', ')))}
        self.until(lambda: now().keys() == places.keys() and all(abs(a - b) < .015 for name in places for a, b in zip(now()[name], places[name])),
                   lambda: f'{places} on {monitor}, not {now()}')

    def replug(self):
        """A row can stop before it brings the monitor back."""
        if not all(monitor['in_use'] for monitor in self.state().monitors.values()):
            self.do('monitors SIGUSR2 2')

    def reset(self):
        self.replug()
        self.do('ipc config animation.workspace_change none; ipc config animation.profile none')
        super().reset()
        self.do('ipc subspace -f pair; ipc subspace -l columns; ipc monitor -f HEADLESS-1; ipc subspace -f pair; forget')


def stream(stage, focus='e'):
    """A swipe is no news until the fingers let go. Then one patch has all windows with their new places and monitors."""
    stage.do(f'{FIVE}; node a -f; begin')
    stage.still()
    client = Stream(stage)
    client.until(lambda windows: windows)
    names = {w['id']: w['app_id'] for w in client.windows.values()}
    monitors = lambda: ' '.join(f"{names[w['id']]}{client.monitors[str(w['monitor'])]['connector'][-1]}" for w in client.windows.values())  # noqa: E731
    assert sorted(monitors().split()) == ['a1', 'b1', 'c2', 'd2', 'e2'], monitors()
    client.sent.clear()
    for step in range(1, 30):
        stage.do(f'fingers {step * 20} {step * 30}')
    client.do('query', '-T')
    assert 'windows' not in client.sent, f'the swipe sends {client.sent}'
    stage.do(f'fake swipe end 1200; focus {focus}')
    client.do('query', '-T')
    assert client.sent.count('windows') == 1, f'the end of the swipe sends {client.sent}'
    assert sorted(monitors().split()) == ['a1', 'b1', 'c1', 'd2', 'e2'], monitors()
    assert all(s['shown'] for s in client.subspaces.values() if s['name'] == 'pair'), client.subspaces


def told(stage, cases):
    """The stream has the monitor, the place and the focus of each window, also when shale itself passes the focus. Behind a name:
    the monitor, x, then F for fullscreen, - for not visible and * for the focus."""
    wide = lambda names: '; '.join(f'open {n}; node {n} -r 1' for n in names)  # noqa: E731
    for first, *turns in cases:
        stage.reset()
        stage.do(f'{wide(first)}; node {first[0]} -f')
        client = Stream(stage)
        client.until(lambda windows: windows)
        for steps, want in turns:
            stage.do(steps)
            stage.still()
            client.do('query', '-T')
            got = [f"{w['app_id']}{(w['monitor'] or {'connector': '0'})['connector'][-1]}:{w['box']['x']}{'F' * w['fullscreen']}"
                   f"{'' if w['visible'] else '-'}{'*' * w['focused']}" for w in client.listed()]
            assert sorted(got) == sorted(want.split()), f'{first}, {steps}: the stream has {sorted(got)}, not {want}'
        client.close()


def scale(stage):
    """A column over the edge has the scale and the frames of the monitor with most of it, and that changes only at rest."""
    stage.do(f'ipc monitor {RIGHT} --mode 1920x1080 --scale 1.5')
    stage.measure()
    wire = Wire(stage)
    stage.do('open a; open c; node a -f')
    for step in ('window b 1280 720', 'bind m wp_fractional_scale_manager_v1', 'm.get_fractional_scale f b', 'b.commit'):
        wire(*step.split())
    told = lambda: [e.split()[1] for e in wire.events if e.startswith('f.preferred_scale')]  # noqa: E731
    stage.do('row a 0 640, b 640 640, c 1280 640')
    stage.until(lambda: told() == ['120'], lambda: f'the scale of the left monitor, not {told()}')
    for steps, want in ((f'node b -r 0.7; node a -f; row a 0 640, b 640 896, c 1536 640', ['120']),  # 256 of 896 are on the right one
                        (f'node a -r 1; row a 0 1280, b 1280 896, c 2176 640', ['120', '180']),
                        (f'node a -r 0.8; row a 0 1024, b 1024 896, c 1920 640', ['120', '180']),
                        ('node a -r 0.5; row a 0 640, b 640 896, c 1536 640', ['120', '180', '120'])):
        stage.do(steps)
        stage.still()
        wire.sync()
        assert told() == want, f'{steps}: the scales are {told()}, not {want}'
    # The fingers move it over the edge and back.
    stage.do('node c -f; open d; node a -f; row a 0 640, b 640 896, c 1536 640, d 2176 640; begin; fingers 200 300; fingers 20 600; fingers 200 900; fingers 0 1500; fake swipe end 2000; focus a')
    stage.still()
    wire.sync()
    assert told() == ['120', '180', '120'], f'a swipe: the scales are {told()}'
    wire.events.clear()
    wire('b.frame', 'back')
    wire('b.damage', '0', '0', '9', '9')
    wire('b.commit')
    stage.wait(lambda: any(e.startswith('back.done') for e in wire.events), 'a frame')
    wire.close()


def edge(stage):
    """A column over the edge looks on both monitors as a floating window at the same place: each draws its own part of the
    border, the corners, the shadow and the blur."""
    wrong = []
    stage.do('ipc config corner.radius 24; ipc config inner_gap 80; ipc config shadow.enabled true; ipc config shadow.blur_sigma 6; '
             'ipc config blur.enabled true; ipc config blur.tiled_backdrop exact; ipc rule -a * opacity=0.8')
    for left, right in (('1280x720', '1'), ('1280x720', '1')), (('1280x720', '1'), ('1920x1080', '1.5')), (('1600x900', '1.25'), ('1280x720', '1')):
        for monitor, (mode, scale) in (LEFT, left), (RIGHT, right):
            stage.ipc('monitor', monitor, '--mode', mode, '--scale', scale)
        # Without c, b is the last column, and the row stays when it floats.
        stage.do('open a; open b; node b -r 0.7')
        stage.node('b', '-z', 'right', -((stage.windows()['b']['box']['width'] - 12) % 8), 0)  # the client draws a width in steps of 8
        stage.do('node a -f')
        box = stage.windows()['b']['box']
        assert box['x'] < 1000 and box['x'] + box['width'] > 1400, box
        column = pictures(stage, LEFT, RIGHT)
        stage.do('node b -t floating')
        stage.rest()
        now = stage.windows()['b']['box']
        stage.node('b', '-z', 'right', box['width'] - now['width'], 0)
        stage.node('b', '-z', 'bottom', 0, box['height'] - now['height'])
        stage.rest()
        now = stage.windows()['b']['box']
        stage.node('b', '-v', box['x'] - now['x'], box['y'] - now['y'])
        stage.do('node a -f')
        stage.box('b', *box.values())
        free = pictures(stage, LEFT, RIGHT)
        for monitor in LEFT, RIGHT:
            if min(changed(column[monitor], free[monitor])[2:]) > 1:
                wrong.append(f'{left}, {right}: {monitor} differs from a floating window at {changed(column[monitor], free[monitor])}')
            if not any(pixel != 0 for pixel in free[monitor][2]):
                wrong.append(f'{left}, {right}: {monitor} is black')
        stage.do('close a; close b')
    assert not wrong, '\n'.join(wrong)


def private(stage):
    """A private column over the edge is on both monitors, and in no picture of either."""
    grey, black = '808080', '000000'
    stage.do(f'ipc monitor -f {RIGHT}')
    stage.start('right')('layer', 'right', 'background', '0')
    stage.do(f'ipc monitor -f {LEFT}')
    stage.start('left')('layer', 'left', 'background', '0')
    stage.do('ipc subspace -f pair; open a; open p; node p -r 0.7; node a -f; row a 0 640, p 640 896')
    for rule, hidden in ('hide', grey), ('black', black):
        stage.do(f'ipc rule -r all; ipc rule -a p private={rule}')
        for monitor, x in (LEFT, 900), (RIGHT, 40):
            area = x, 300, 60, 40
            stage.until(lambda: stage.look(monitor, *area) == hidden, lambda: f'{rule}: a picture of {monitor} shows {stage.look(monitor, *area)}, not {hidden}')
            assert stage.shown(monitor, *area) == grey, f'{rule}: the monitor {monitor} shows {stage.shown(monitor, *area)}'


if __name__ == '__main__':
    with Span(CONFIG) as stage:
        {'commands': lambda: scroll_layout.table(stage, COMMANDS), 'pointer': lambda: scroll_layout.table(stage, POINTER),
         'swipe': lambda: scroll_layout.table(stage, SWIPE), 'overview': lambda: scroll_layout.table(stage, OVERVIEW),
         'change': lambda: scroll_layout.table(stage, CHANGE),
         'stream': lambda: stream(stage), 'told': lambda: told(stage, ROW_TOLD), 'scale': lambda: scale(stage), 'edge': lambda: edge(stage), 'private': lambda: private(stage)}[sys.argv[1]]()
