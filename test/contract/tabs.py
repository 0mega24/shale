#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Tabs: several windows in one cell, below a row that names them.

tabs.py commands|places|row|hands|shell"""
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import maximize  # noqa: E402
import scroll_layout  # noqa: E402
from maximize import LAYOUTS, Maximize  # noqa: E402
from session import pixel, pixels_of  # noqa: E402
from stage import FAKES  # noqa: E402

CONFIG = maximize.CONFIG + '''config{["tabs.enabled"] = true, ["tabs.new_window"] = "beside",
    ["tabs.focused_color"] = "#7D4A5F", ["tabs.shown_color"] = "#4A3A55", ["tabs.hidden_color"] = "#2B2034", ["tabs.urgent_color"] = "#900000"}
'''
# `tabs *a b, c *d`: the rows from the left, and the tab of each that shows. The monitor is 1280x720.
TWO = 'open a; open b; node b --tab a; tabs a *b'
THREE = 'open a; open b; open c; node b --tab a; node c --tab b; tabs a b *c'
SIDE = 'open a; open b; open c; node b --tab a; tabs a *b'
COMMANDS = [
    ('a window joins, and leaves', f'open a; box a 10 10 1260 700; open b; node b --tab a; tabs a *b; box a 10 28 1260 682; box b 10 28 1260 682; focus b; '
     'node b --untab; tabs none; box a 10 10 625 700; box b 645 10 625 700'),
    ('it joins right after the target', f'{SIDE}; node c --tab a; tabs a *c b; focus c'),
    ('one without the focus joins behind', 'open a; open b; node a --tab b; tabs *b a; focus b'),
    ('a new window joins the focus', 'ipc config tabs.new_window join; open a; open b; tabs none; node b --tab a; open c; tabs a b *c; node a -f; open d; tabs a *d b c; focus d'),
    ('or not', 'ipc config tabs.new_window join; ipc config tabs.enabled false; open a; open b; tabs none; box a 10 10 625 700; fails node a --tab b'),
    ('show', f'{THREE}; node --tab-show next; tabs *a b c; focus a; node --tab-show prev; tabs a b *c; node --tab-show prev; tabs a *b c; node a -f; tabs *a b c'),
    ('show in a row without the focus', f'{SIDE}; focus c; node a --tab-show next; focus b; node b --tab-show next; focus a; tabs *a b; node c -f; tabs *a b'),
    ('order', f'{THREE}; node c --tab-order 0; tabs *c a b; node c --tab-order next; tabs a *c b; node a --tab-order 99; tabs *c b a; node a --tab-order 2; tabs *c b a; '
     'node a --tab-order prev; tabs *c a b; fails node c --tab-order prev; fails node b --tab-order next; tabs *c a b'),
    ('what is refused', 'open a; open b; fails node a --tab a; fails node a --tab; fails node --untab; fails node --tab-show next; fails node --tab-show up; fails node --tab-order 0; '
     'fails node --tab-order -1; fails node --tab-order x; node b -t floating; fails node a --tab b; tabs none'),
    ('close', f'{THREE}; close c; tabs a *b; focus b; close a; tabs none; box b 10 10 1260 700'),
    ('close one that is hidden', f'{THREE}; close b; tabs a *c; focus c'),
    ('a direction goes out of the row', f'{SIDE}; node b -f; node -f east; focus c; node -f west; focus b; node b -v east; tabs none; node a -f'),
    ('floating, and back in the row', f'{THREE}; node b -t floating; tabs a *c; is_ b visible True; node b -t tiled; tabs a b *c; node b -f; tabs a *b c'),
    ('fullscreen has no row', f'{TWO}; node b -t fullscreen; tabs none; box b 0 0 1280 720; is_ a visible False; node b -t fullscreen; tabs a *b; box b 10 28 1260 682'),
    ('and another tab shows then', f'{TWO}; node b -t fullscreen; node a -f; is_ b fullscreen True; node b -t fullscreen; node a -f; tabs *a b'),
    ('two are fullscreen, and one ends', f'{THREE}; node c -t fullscreen; node a -t fullscreen; node a -t fullscreen; is_ c fullscreen True; is_ a fullscreen False; '
     'node c -t fullscreen; node c -f; tabs a b *c'),
    ('a new window joins behind a fullscreen one', f'ipc config tabs.new_window join; {TWO}; node b -t fullscreen; open c; box c 10 28 1260 682; node b -t fullscreen; node b -f; tabs a *b c'),
    ('a fullscreen one stays in its row', f'{TWO}; node b -t fullscreen; says node b --untab: a fullscreen window stays in its row; node b -t fullscreen; tabs a *b'),
    ('each one has a card, also behind a fullscreen or a maximized one', f'{THREE}; ' + '; '.join(
        f'{how}ipc overview open --style windows; has_cards a b c; ipc overview close; still' for how in ('', 'node c -t fullscreen; ', 'node c -t fullscreen; node c -t maximized; '))),
    ('maximized has no row', f'{SIDE}; node b -t maximized; tabs none; box b 10 10 1260 700; is_ a visible False; is_ c visible False; node b -t maximized; tabs a *b; is_ c visible True'),
    ('the focus on another tab ends it', f'{SIDE}; node b -t maximized; node a -f; is_ b maximized False; tabs *a b; is_ c visible True'),
    ('minimized', f'{THREE}; node c -g minimized=on; tabs a *b; node b -g minimized=on; tabs none; box a 10 10 1260 700; node c -f; tabs a *c; node b -f; tabs a *b c'),
    ('another workspace and back', f'{TWO}; ipc subspace -f two; tabs none; is_ b visible False; ipc subspace -f one; tabs a *b; is_ a visible False; node a -w two; tabs none; box b 10 10 1260 700'),
    ('on the other monitor', f'{TWO}; ipc subspace -f side; open s; open t; node t --tab s; tabs a *b, s *t; node b --tab s; tabs s b *t; box b 1290 28 1260 682; is_ a visible True'),
    ('the row of a pseudo-tiled window is as wide as it', f'{SIDE}; node b -t floating; node b -t pseudo_tiled; tabs a *b; node a -f; tabs *a b'),
    ('a swap with a tab', f'{SIDE}; node c -s a; tabs *c b; box a 645 10 625 700'),
    ('beside a tab', f'{SIDE}; node c -n a; tabs a *b; node a -n c; tabs none'),
    ('the height', f'{TWO}; ipc config tabs.height 30; tabs a *b; box b 10 40 1260 670; ipc config tabs.height 0; tabs a *b; box b 10 10 1260 700; node --tab-show next; tabs *a b; '
     'fails config tabs.height 201'),
    ('without a border', f'{TWO}; ipc config border_width 0; tabs a *b; ipc config border_width 6; tabs a *b'),
    ('the setting ends', f'{THREE}; ipc config tabs.enabled false; tabs none; is_ a visible True; is_ b visible True; is_ c visible True; ipc config tabs.enabled true; tabs none'),
    ('a reload', f'{THREE}; reload; tabs a b *c'),
    ('its monitor goes and comes back', 'ipc subspace -f side; open a; open b; open c; node b --tab a; tabs a *b; monitors SIGHUP 1; monitors SIGUSR2 2; tabs a *b; is_ c visible True'),
    ('while its monitor is away no other one shows', f'ipc subspace -f side; {TWO}; monitors SIGHUP 1; says node b --tab-show next: the monitor is not in use; monitors SIGUSR2 2; tabs a *b'),
    ('a workspace goes, and the one that gets its windows has no tabs', f'lines two; ipc subspace -f two; {TWO}; lines; tabs none; is_ a visible True; is_ b visible True; reload'),
    ('the line of its workspace changes', f'ipc subspace -f two; {TWO}; other_line; tabs a *b; is_ a visible False; reload'),
    # Last: the setting of the monitor stays.
    ('one monitor alone', f'ipc config tabs.enabled false; ipc config -m HEADLESS-2 tabs.enabled true; open a; open b; fails node b --tab a; ipc subspace -f side; '
     'open s; open t; node t --tab s; tabs s *t; ipc config -m HEADLESS-2 tabs.enabled false; tabs none'),
]
PLACES = [
    *[(f'in the layout {layout}', f'ipc subspace -l {layout}; {SIDE.split("; tabs")[0]}; node b -f; tabs a *b; node a -f; tabs *a b; is_ b visible False; node c --tab a; tabs *a c b; '
       'node b -f; node b --untab; is_ b visible True; close c; node a -f; tabs none') for layout in LAYOUTS],
    ('another layout', f'{SIDE}; ' + '; '.join(f'ipc subspace -l {layout}; node b -f; tabs a *b' for layout in LAYOUTS)),
    ('a row of columns that moves', 'ipc subspace -l columns; open a; open b; node b --tab a; open c; open d; tabs none; node a -f; tabs *a b; is_ b visible False; node d -f; tabs none; is_ a visible False'),
]

FOCUSED, SHOWN, HIDDEN, URGENT, NOTHING, WINDOW = '7d4a5f', '4a3a55', '2b2034', '900000', '000000', '808080'
# `colors a X b Y`: of the fields of these tabs. `click b`: on its field, which no client hears of.
ROW = [
    ('the colors', f'{SIDE}; colors a {HIDDEN} b {SHOWN}; node b -f; colors a {HIDDEN} b {FOCUSED}; node a -f; colors a {FOCUSED} b {HIDDEN}; node b -g urgent=on; '
     f'colors a {FOCUSED} b {URGENT}; ipc config tabs.shown_color #112233; node c -f; colors a 112233 b {URGENT}; ipc config tabs.shown_color #4A3A55'),
    ('the colors of the border', f'{SIDE}; plain; ipc config focused_border_color #AA0000; ipc config unfocused_border_color #008800; colors a 004400 b 008800; node b -f; colors a 004400 b aa0000; '
     'ipc config monitor_focused_border_color #FFFFFF; ipc monitor -f HEADLESS-2; colors a 004400 b 008800'),  # no state of the border
    ('a click', f'{SIDE}; forget; click a; focus a; tabs *a b; colors a {FOCUSED} b {HIDDEN}; click a; click b; focus b; tabs a *b; silence'),
    *([('a finger', f'{THREE}; finger_on a; focus a; tabs *a b c; finger_on c; focus c'),
       ('a pen', f'{THREE}; pen_on a; focus a; tabs *a b c; pen_on b; focus b')] if FAKES else []),
    ('in monocle no other window lies over it', f'ipc subspace -l monocle; {SIDE}; focus c; node b -f; colors a {HIDDEN} b {FOCUSED}; click a; focus a; tabs *a b; hold a; onto b; release; tabs b *a; '
     f'node c -f; pixel_at 100 5 {WINDOW}; node a -f; colors b {HIDDEN} a {FOCUSED}'),
    ('a click on the row of the other monitor', f'{TWO}; ipc subspace -f side; open s; open t; node t --tab s; click a; focus a; click s; focus s; tabs *a b, *s t'),
    ('a floating window lies over it', f'{TWO}; open f fixed; node f -v -300 -270; still; click a at 260 25; focus f; tabs a *b'),
    ('it moves with its window', f'{SIDE}; node b -z right 200 0; colors a {HIDDEN} b {SHOWN}; click a; focus a; ipc subspace -f two; empty; ipc subspace -f one; colors a {FOCUSED} b {HIDDEN}'),
    ('a hidden one gets no frames', f'{TWO}; still; w: draw a; silent a; node a -f; heard w frame a'),
    ('it ends with the tabs', f'{TWO}; close b; pixel_at 100 20 {WINDOW}; open b; node b --tab a; close a; pixel_at 100 20 {WINDOW}; node b -c; gone b; empty'),
    ('without a height', f'{TWO}; ipc config tabs.height 0; pixel_at 100 20 {WINDOW}; w: listen pointer; click b at 300 25; focus b'),
    ('fullscreen, maximized', f'{TWO}; node b -t fullscreen; pixel_at 100 20 {WINDOW}; node b -t fullscreen; colors a {HIDDEN} b {FOCUSED}; node b -t maximized; pixel_at 100 20 {WINDOW}; node b -t maximized; '
     f'colors a {HIDDEN} b {FOCUSED}'),
    ('a shell draws it', f'{THREE}; ipc config tabs.drawn_by shell; colors a {NOTHING} b {NOTHING} c {NOTHING}; click a; focus a; tabs *a b c; ipc config tabs.drawn_by shale; colors a {FOCUSED} b {HIDDEN}'),
    ('the overview has no row', f'{TWO}; ipc overview open; still; without {HIDDEN}; without {FOCUSED}; ipc overview close; still; colors a {HIDDEN} b {FOCUSED}'),
    *((f'the frame is that of one window, {scale}, radius {radius}, border {border}', f'ipc config border_width {border}; ipc monitor HEADLESS-1 --scale {scale}; ipc config corner.radius {radius}; ipc config tabs.focused_color #808080; '
       'ipc config tabs.hidden_color #808080; open a; learn_frame; open b; node b --tab a; same_frame; ipc monitor HEADLESS-1 --scale 1') for scale, radius, border in ((1, 0, 6), (1, 16, 6), (1.25, 16, 6))),
]

PAIRS = 'open a; open b; open c; open d; node b --tab a; node d --tab c; tabs a *b, c *d'
MOD, FREE = 'still; hand: modifiers 64', 'release; hand: modifiers 0'
# `hold b`: a press on its tab. `onto a`: the pointer goes to the field of a.
HANDS = [
    *[(f'along the row, {layout}', f'ipc subspace -l {layout}; open a; open b; open c; node b --tab a; node c --tab b; hold c; onto a; release; tabs *c a b; '
       'hold a; onto b; release; tabs c b *a; focus a') for layout in LAYOUTS],
    ('a click that slips is no drag', f'{THREE}; slip a; tabs *a b c'),
    ('into another row', f'{PAIRS}; hold b; onto c; release; tabs *b c d; focus b; box a 10 10 625 700; hold c; onto d; release; tabs b d *c'),
    ('its last place', f'{PAIRS}; hold a; pull 1255 20; release; tabs c d *a'),
    ('a window goes into a row', f'{SIDE}; {MOD}; move 900 400; press; onto a; {FREE}; tabs *c a b'),
    ('the top of a window makes a row', f'open a; open b; {MOD}; move 900 400; press; move 300 20; {FREE}; tabs a *b; box b 10 28 1260 682'),
    ('also where a row has no height', f'ipc config tabs.height 0; open a; open b; {MOD}; move 900 400; press; move 300 20; {FREE}; tabs a *b'),
    ('without tabs it is the edge', f'ipc config tabs.enabled false; open a; open b; {MOD}; move 900 400; press; move 300 20; {FREE}; tabs none; box b 10 10 1260 345'),
    ('below the row it is the edge', f'{SIDE}; {MOD}; move 900 400; press; move 300 60; {FREE}; tabs a *b; box c 10 10 1260 345'),
    ('out, to an edge of its own cell', f'{TWO}; hold b; pull 1200 400; release; tabs none; box a 10 10 625 700; box b 645 10 625 700; focus b'),
    ('out of a row of three', f'{THREE}; hold a; pull 30 400; release; tabs b *c; box a 10 10 625 700; focus a'),
    ('its own middle is nothing', f'{TWO}; hold b; pull 640 400; release; tabs a *b; focus b'),
    ('out, beside another one', f'{SIDE}; hold b; pull 900 690; release; tabs none; box b 645 365 625 345; focus b'),
    ('out, to the other monitor', f'{TWO}; hold b; pull 1900 400; release; tabs none; box a 10 10 1260 700; box b 1290 10 1260 700; focus b'),
    ('out, on a canvas', f'ipc subspace -l canvas; {TWO}; hold b; pull 640 690; release; tabs none; is_ a visible True; focus b'),
    ('an X11 window', 'open a; x11 X; node X --tab a; tabs a *X; click a; focus a; tabs *a X; click X; focus X; hold X; onto a; release; tabs *X a; node X --untab; is_ a visible True'),
    ('it closes in the drag', f'{TWO}; hold b; pull 640 400; close b; release; tabs none; box a 10 10 1260 700; click a at 640 400; focus a'),
    ('the key t', 'open a; open b; node b --pick-place; key 20; picks target; key 35; picks edge 10,10,625,18; key 20; tabs a *b; focus b; node b --untab; '
     'ipc config tabs.enabled false; node b --pick-place west; picks edge; key 20; picks edge; key 1; tabs none'),
    ('the key t at a row', f'{SIDE}; node c --pick-place west; picks edge 16,16,613,18; key 20; tabs a b *c'),
]

OWN = {'focused': '30c030', 'shown': '208020', 'hidden': '104010'}
DRAWN = f'ipc config tabs.drawn_by shell; {THREE}; shell'
# A shell that has only the stream and the commands. `paint`: it draws the state. `serve`: it does what the pointer asked of it.
SHELL = [
    ('it draws the row, and shale takes the clicks', f'{DRAWN}; paint; own a hidden b hidden c focused; click a; focus a; paint; own a focused b hidden c hidden; hold a; onto c; release; '
     'tabs b c *a; paint; own b hidden c hidden a focused'),
    ('it takes the clicks', f'{DRAWN}; input 28; paint; click a; focus c; serve; focus a; tabs *a b c; paint; own a focused b hidden c hidden; hold a; onto c; release; tabs *a b c; '
     'serve; tabs b c *a; paint; own b hidden c hidden a focused'),
    ('it joins and lets go', f'{DRAWN}; open d; paint; own a hidden b hidden c shown; node d --tab a; paint; own a hidden d focused b hidden c hidden; node d --untab; node a --untab; paint; own b hidden c shown'),
    ('it draws them elsewhere', f'ipc config tabs.height 0; {DRAWN}; box c 10 10 1260 700; input 720; paint; own a hidden b hidden c focused; click b at 640 715; serve; focus b; tabs a *b c; paint; '
     'own a hidden b focused c hidden'),
]


class Tabs(Maximize):
    def rows(self):
        state = self.state()
        groups = {}
        for tab in state.tabs.values():
            groups.setdefault(tab['group'], []).append(tab)
        return sorted((sorted(row, key=lambda tab: tab['order']) for row in groups.values()), key=lambda row: (row[0]['box']['x'], row[0]['box']['y']))

    def told(self):
        windows = self.state().windows
        return ', '.join(' '.join('*' * tab['shown'] + windows[str(tab['id'])]['app_id'] for tab in row) for row in self.rows()) or 'none'

    def tabs(self, *want):
        want = ' '.join(want)
        self.until(lambda: self.told() == want, lambda: f'the rows are {self.told()}, not {want}')
        # A hidden one goes with the next frame.
        self.until(lambda: all(self.state().windows[str(tab['id'])]['visible'] == tab['shown'] for row in self.rows() for tab in row),
                   lambda: f'only the shown tabs of {want} to be visible')
        windows = self.state().windows
        height, border = int(self.ipc('config', 'tabs.height')), int(self.ipc('config', 'border_width'))
        for row in self.rows():
            assert [tab['order'] for tab in row] == [*range(len(row))], row
            front = next(windows[str(tab['id'])] for tab in row if tab['shown'])
            assert sum(tab['shown'] for tab in row) == 1, row
            box, first, last = front['box'], row[0]['box'], row[-1]['box']
            bare = self.stream.subspaces[str(front['subspace'])]['layout'] == 'monocle'
            got = self.root(front['id'])['tabs']
            assert got == [f'{tab["id"]:#x}' for tab in row], (got, row)
            if height == 0:
                assert all(tab['box']['width'] == 0 for tab in row), row
                continue
            side = 0 if bare else border  # a monocle has none
            assert first['x'] == box['x'] + side and last['x'] + last['width'] == box['x'] + box['width'] - side, (row, box)
            assert all(tab['box']['height'] == height and tab['box']['y'] == box['y'] + side - height for tab in row), (row, box)
            assert all(b['box']['x'] == a['box']['x'] + a['box']['width'] + 1 for a, b in zip(row, row[1:])), row
            assert max(tab['box']['width'] for tab in row) - min(tab['box']['width'] for tab in row) <= 2, row

    def field(self, name):
        tab = self.state().tabs[str(self.windows()[name]['id'])]['box']
        return tab['x'] + tab['width'] / 2, tab['y'] + tab['height'] / 2

    def colors(self, *want):
        """Beside the middle: there the pointer can be, which is in the picture."""
        want = dict(zip(want[::2], want[1::2]))

        def got():
            frame = self.capture()
            return {name: bytes(pixel(frame, int(self.field(name)[0]) - 40, int(self.field(name)[1]))).hex() for name in want}
        self.until(lambda: got() == want, lambda: f'the fields {want}, not {got()}')

    def named_command(self, *command):
        ids = {name: window['id'] for name, window in self.windows().items()}
        return self.command(*(ids.get(word, word) for word in command))

    def fails(self, *command):
        assert not self.named_command(*command)['ok'], f'{" ".join(command)} works'

    def says(self, *words):
        """`says node b --untab: the error`"""
        command, error = ' '.join(words).split(': ')
        got = self.named_command(*command.split())
        assert not got['ok'] and got['error'] == error, got

    def has_cards(self, *want):
        def got():
            state = self.state()
            return sorted(state.windows[id]['app_id'] for id in state.cards)
        self.until(lambda: got() == list(want), lambda: f'the cards {want}, not {got()}')

    def x11(self, name):
        self.x11_display()
        self.start(name, program='X11_TEST_CLIENT_BIN')
        self.do(f'{name}: open {name}')

    def shell(self):
        self.start('s')
        self.do('s: layer shell bottom 0; s: reach shell 0; s: listen pointer')
        self.wait(lambda: self.named['s'].take('mapped shell'), 'the shell')

    def input(self, height):
        self.do(f's: reach shell {height}')

    def places(self):
        """Where the shell draws each tab: in the row, or in the gap at the lower edge when that has no height."""
        rows = self.rows()
        return {tab['id']: tab['box'] if tab['box']['width'] else dict(x=10 + 420 * tab['order'], y=712, width=419, height=8) for row in rows for tab in row}

    def paint(self):
        focus = self.state().focus['window']
        tabs = self.stream.tabs
        words = []
        for id, box in self.places().items():
            kind = 'hidden' if not tabs[str(id)]['shown'] else 'focused' if id == focus else 'shown'
            words += [*box.values(), OWN[kind]]
        self.named['s']('fields', 'shell', *map(str, words))

    def own(self, *want):
        """These fields are on the monitor, and nothing that shale draws for tabs."""
        want = dict(zip(want[::2], (OWN[kind] for kind in want[1::2])))

        def got():
            frame, places, windows = self.capture(), self.places(), self.windows()
            boxes = {name: places[windows[name]['id']] for name in want}
            return {name: {bytes(pixel(frame, x, y)).hex() for x in (box['x'], box['x'] + box['width'] - 1) for y in (box['y'], box['y'] + box['height'] - 1)}
                    for name, box in boxes.items()}
        self.until(lambda: got() == {name: {color} for name, color in want.items()}, lambda: f'the fields {want}, not {got()}')
        for color in FOCUSED, SHOWN, HIDDEN, URGENT:
            self.without(color)

    def serve(self):
        client = self.named['s']
        client('sync')
        pressed = None

        def tab_at():
            at = self.at_shell  # also from before: a press where the pointer is has no motion
            return next((id for id, box in self.places().items() if box['x'] <= at[0] < box['x'] + box['width'] and box['y'] <= at[1] < box['y'] + box['height']), None)
        for event in list(client.events):
            word, *words = event.split()
            if word in ('enter', 'motion'):
                self.at_shell = float(words[1]), float(words[2])
            elif word == 'press':
                pressed = tab_at()
                self.ipc('node', pressed, '-f')
            elif word == 'release' and tab_at() != pressed:
                self.ipc('node', pressed, '--tab-order', self.state().tabs[str(tab_at())]['order'])
        client.events.clear()

    def pixel_at(self, x, y, want):
        def got():
            return bytes(pixel(self.capture(), int(x), int(y))).hex()
        self.until(lambda: got() == want, lambda: f'{want} at {x} {y}, not {got()}')

    def without(self, color):
        assert not pixels_of(self.capture(), color), f'{color} is on a monitor'

    def empty(self):
        self.until(lambda: self.told() == 'none', self.told)
        self.pixel_at(100, 20, NOTHING)

    def click(self, name, _='', x=None, y=None):
        self.move(*((float(x), float(y)) if x else self.field(name)))
        self.press()
        self.release()

    def onto(self, name):
        self.move(*self.field(name))

    def hold(self, name):
        self.still()  # a window is a target where it has drawn
        self.onto(name)
        self.press()

    def pull(self, x, y):
        """A drag has a first motion, and one at its end."""
        self.move(int(x) - 20, int(y))
        self.move(x, y)

    def slip(self, name):
        tab = self.state().tabs[str(self.windows()[name]['id'])]['box']
        self.move(tab['x'] + tab['width'] - 3, tab['y'] + 5)
        self.press()
        self.move(tab['x'] + tab['width'] + 3, tab['y'] + 5)
        self.release()

    def picks(self, step, box=None):
        """The step of the chord, and what the key t shows."""
        def got():
            move = self.state().pick_place
            keys = {key['key']: ','.join(map(str, key['box'].values())) for key in move['next']} if move else {}
            return move and move['step'], keys.get('t')
        self.until(lambda: got() == (step, box), lambda: f'{step} {box}, not {got()}')

    def finger_on(self, name):
        self.tap(*self.field(name))

    def pen_on(self, name):
        x, y = self.field(name)
        for what in 'in', 'down', 'up', 'out':
            self.fake('pen', what, x / self.width, y / self.height)
            self.settle()

    def silence(self):
        self.settle()
        assert not [e for e in self.named['w'].events if e.startswith(('press', 'release', 'enter', 'motion'))], self.named['w'].events

    def gone(self, name):
        self.wait(lambda: name not in self.windows(), f'the end of {name}')

    def plain(self):
        for key in 'focused', 'shown', 'hidden':
            self.ipc('config', f'tabs.{key}_color', '')

    def learn_frame(self):
        self.still()
        self.frame = self.capture('HEADLESS-1')

    def same_frame(self):
        """The left end: at the right one a client with whole cells leaves a rest."""
        self.still()
        frame = self.capture('HEADLESS-1')
        worst = max((max(abs(a - b) for a, b in zip(pixel(self.frame, x, y), pixel(frame, x, y))), x, y) for x in range(120) for y in range(120))
        assert worst[0] <= 8, f'another pixel: {worst}'

    def reload(self, config=CONFIG):
        (self.path/'config/shale/init.lua').write_text(config)
        self.signal(signal.SIGUSR1)
        self.stream.catch_up()

    def other_line(self):
        self.reload(CONFIG.replace('workspace("two", {"HEADLESS-1"})', 'workspace("two", {"any"})'))

    def lines(self, tabs=None):
        """Tabs only in the workspace two, or no such workspace."""
        config = CONFIG + 'config("tabs.enabled", false)\n'
        self.reload(config + f'config_for("{tabs}", "tabs.enabled", true)\n' if tabs else config.replace('workspace("two", {"HEADLESS-1"})', ''))

    def reset(self):
        super().reset()
        self.do('ipc config tabs.enabled true; ipc config tabs.new_window beside; ipc config tabs.height 18; ipc config border_width 6; '
                'ipc config tabs.drawn_by shale; ipc config tabs.focused_color #7D4A5F; ipc config tabs.shown_color #4A3A55; ipc config tabs.hidden_color #2B2034; '
                'ipc config corner.radius 0; ipc config focused_border_color #5CC4C4; ipc config unfocused_border_color #2F4256')


if __name__ == '__main__':
    with Tabs(CONFIG) as stage:
        scroll_layout.table(stage, {'commands': COMMANDS, 'places': PLACES, 'row': ROW, 'hands': HANDS, 'shell': SHELL}[sys.argv[1]])
