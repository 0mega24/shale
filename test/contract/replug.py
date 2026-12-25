#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Four monitors, with windows of each kind on each of them, go and come back: nothing else has changed.

Two sessions get the same steps of a user, and only one of them the steps of a dock. Once all monitors are back, both
have the same state in the event stream, with the same ids. `replug.py SEED [ROUNDS]` takes random steps."""
import os
import random
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Failed, Session, share  # noqa: E402

# As fake_edid.so reads them: port, make, model, serial. Two are of one model.
MONITORS = {'laptop': 'eDP-1 Acme Panel 1', 'desk': 'DP-1 Acme Desk 2', 'side': 'DP-2 Acme Desk 3', 'tv': 'HDMI-A-1 Acme Wall 4',
            'beam': 'DP-9 Acme Beam 5'}  # no line names the last one, so it is blank
HERE = {'laptop': '1280x720 1 0,0', 'desk': '1920x1080 1 1280,0', 'side': '1280x720 1.25 3200,0', 'tv': '1920x1080 1.5 0,720'}
OTHER = {'laptop': '1280x720 1 0,0', 'desk': '1280x720 1 1280,0', 'side': '1920x1200 1 2560,0', 'tv': '1280x1024 1 0,720'}
WORKSPACES = '''
workspace("mail", {"laptop"}) workspace("web", {"desk", "laptop"}) workspace("code", {"laptop"}, {"desk", "laptop"})
workspace("chat", {"side"}) workspace("film", {"tv", "any"}) workspace("full", {"side", "any"})
workspace("game", {"tv", "side", "desk"}) workspace("free", {"any"})
'''
# Where the windows are: two tiled ones with their own ratio, a floating one, and so on. The letter is the kind.
PLACES = {'laptop': 'mail', 'desk': 'web', 'side': 'chat', 'tv': 'film'}
KINDS = {'a': [], 'b': ['-r', '0.3'], 'f': ['-t', 'floating'], 's': ['-g', 'sticky=on'], 'x': ['-t', 'floating'], 'p': None}


def config(modes=HERE, places=True):
    text = 'config{["animation.profile"] = "none", ["monitor.primary"] = {"laptop", "tv"}}\n'
    for name, mode in modes.items():
        size, scale, pos = mode.split()
        text += f'monitor("{":".join(MONITORS[name].split()[1:])}", {{name = "{name}", mode = "{size}@60", scale = {scale}'
        text += f', position = {{{pos}}}}})\n' if places else '})\n'
    return text + WORKSPACES


class Desk(Session):
    def __init__(self, docks):
        super().__init__(config(), WLR_HEADLESS_OUTPUTS='1', LD_PRELOAD=os.environ['FAKE_EDID_SO'])
        self.docks = docks  # this one gets the steps of the dock
        self.env['FAKE_EDID'] = str(self.path/'edid')
        self.edid('laptop')
        self.plugged = ['laptop']

    def edid(self, name):
        name, _, port = name.partition('@')
        words = MONITORS[name].split()
        Path(self.env['FAKE_EDID']).write_text(' '.join([port or words[0], *words[1:]]))

    def ids(self):
        return {w['app_id']: str(w['id']) for w in self.state().windows.values()}

    # --- the steps of the dock
    def go(self, count):
        """The newest ones go, without a look in between."""
        for _ in range(int(count)):
            self.server.send_signal(signal.SIGHUP)
            self.ipc('query', '-T')
            self.plugged.pop()

    def come(self, *names):
        for name in names:
            self.edid(name)
            self.signal(signal.SIGUSR2)
            self.plugged.append(name.partition('@')[0])

    def blink(self):
        """The newest one goes and comes in one turn of shale, as with a dock that starts again."""
        self.edid(self.plugged[-1])
        for number in (signal.SIGSTOP, signal.SIGHUP, signal.SIGUSR2):
            self.server.send_signal(number)
        self.signal(signal.SIGCONT)

    def modes(self, which):
        """here, other sizes, or auto: the monitors take their places by themselves."""
        (self.path/'config/shale/init.lua').write_text(config(OTHER if which == 'other' else HERE, which != 'auto'))
        self.signal(signal.SIGUSR1)

    def off(self, *names):
        for name in names:
            self.ipc('monitor', name, '--enabled', 'false')

    def on(self, *names):
        for name in names:
            self.ipc('monitor', name, '--enabled', 'true')

    # --- what only the one with a dock has to say, while monitors are away
    def is_(self, what, got, want):
        self.wait(lambda: got() == want, lambda: f'{what} to be {want}, it is {got()}')

    def at(self, name, place, hidden=''):
        """A window is on this monitor/subspace, and inside the monitor. The monitor `-` is none."""
        def got():
            state = self.state()
            window = state.windows[self.ids()[name]]
            monitor = state.monitors.get(str(window['monitor']), {'name': '-'})
            where = f'{monitor["name"]}/{state.subspaces[str(window["subspace"])]["name"]}'
            if monitor['name'] != '-':
                box, of = window['box'], monitor['box']
                if not all(of[x] <= box[x] and box[x] + box[w] <= of[x] + of[w] for x, w in (('x', 'width'), ('y', 'height'))):
                    where += f' at {box}, outside of {of}'
            return where, '' if window['visible'] else 'hidden'
        self.is_(name, got, (place, hidden))

    def box(self, name, *want):
        self.is_(f'the box of {name}', lambda: [*self.state().windows[self.ids()[name]]['box'].values()], [*map(int, want)])

    def ring(self, name, *want):
        """The subspaces of a monitor in their order."""
        def got():
            state = self.state()
            monitor = next(m['id'] for m in state.monitors.values() if m['name'] == name)
            return [s['name'] for s in sorted(state.subspaces.values(), key=lambda s: s['order']) if s['monitor'] == monitor]
        self.is_(f'the subspaces of {name}', got, list(want))

    def focus(self, monitor, name='-'):
        def got():
            state = self.state()
            window = state.windows.get(str(state.focus['window']), {'app_id': '-', 'subspace': state.focus['subspace']})
            assert window['subspace'] == state.focus['subspace'], (window, state.focus)
            return state.monitors[str(state.focus['monitor'])]['name'], window['app_id']
        self.is_('the focus', got, (monitor, name))

    def with_(self, name, other):
        """Two windows are in the same subspace: two of them can have one name."""
        self.is_(f'the subspace of {name}', lambda: self.state().windows[self.ids()[name]]['subspace'], self.stream.windows[self.ids()[other]]['subspace'])

    def beside(self, left, right):
        """Two windows share a monitor, with the same width."""
        a, b = (self.stream.windows[self.ids()[name]]['box'] for name in (left, right))
        assert a['x'] + a['width'] <= b['x'] and a['width'] == b['width'], (left, a, right, b)

    def by_id(self, name):
        """Shows the subspace of a window, which can share its name with another one on this monitor."""
        self.ipc('subspace', '-f', hex(self.stream.windows[self.ids()[name]]['subspace']))

    def refused(self, *command):
        assert not self.stream.do(*command)['ok'], command

    # --- the steps of the user
    def open(self, name, workspace=None):
        if workspace:
            self.ipc('rule', '-a', name, f'workspace={workspace}')
        client = self.x if name.startswith('x') else self.hand
        client('open', name, *(['fixed'] if name[0] in 'fsxp' else []))
        self.wait(lambda: name in self.ids(), name)

    def close(self, name):
        (self.x if name.startswith('x') else self.hand)('close', name)
        self.wait(lambda: name not in self.ids(), name)

    def node(self, name, *args):
        ids = self.ids()
        done = self.stream.do('node', ids[name], *(ids.get(arg, arg) for arg in args))
        assert done['ok'], (name, args, done)

    def show(self, *subspaces):
        for place in subspaces:
            self.ipc(*(['subspace', '-f', place] if '/' in place else ['workspace', '-a', place]))

    def monitor(self, name):
        self.ipc('monitor', '-f', name)

    def size(self, name, width, height):
        """The client takes another size by itself."""
        self.hand('size', name, width, height)

    def take(self, name, width, height, focus):
        """The client takes another size in the commit that answers a change of the focus."""
        self.hand('freeze', name)
        self.node(focus, '-f')
        self.hand('sync')
        self.hand('take', name, width, height)

    def hold(self, name):
        """The client does not answer, until it is let go."""
        self.hand('freeze', name)

    def let(self, name):
        self.hand('thaw', name)
        self.settle()

    def drag(self, name, monitor):
        """The user drags the window to the top left part of the monitor."""
        box, there = self.state().windows[self.ids()[name]]['box'], next(m['box'] for m in self.stream.monitors.values() if m['name'] == monitor)
        self.node(name, '-v', *(str(there[axis] + 50 - box[axis]) for axis in 'xy'))

    def ask(self, name, *box):
        """An X11 window asks for this box, from the corner of its monitor, or for the one that it has."""
        state = self.state()
        window = state.windows[self.ids()[name]]
        there = state.monitors[str(window['monitor'])]['box'] if box else {'x': 2, 'y': 2}  # inside the border
        x, y, width, height = map(int, box or (*(window['box'][k] for k in 'xy'), *(window['box'][k] - 4 for k in ('width', 'height'))))
        self.x('box', name, *map(str, (x + there['x'], y + there['y'], width, height)))
        self.settle()

    def least(self, name, width, height):
        """An X11 window sets the hints of its size."""
        self.x('least', name, width, height)
        self.settle()

    def settle(self):
        """What a client asked for has reached shale."""
        for client in (self.hand, self.x) * 2:
            client('sync')

    def maximize(self, name):
        self.hand('maximize', name)

    def restore(self, name):
        self.hand('restore', name)

    def lock(self):
        self.hand('lock')
        self.wait(lambda: self.hand.take('locked'), 'the lock')

    def unlock(self):
        self.hand('unlock')

    def fill(self):
        self.hand, self.x = self.client(), self.client('X11_TEST_CLIENT_BIN')
        self.hand('modifiers', '0')
        for monitor, workspace in PLACES.items():
            self.ipc('subspace', '-f', f'{monitor}/{workspace}')
            for kind, args in KINDS.items():
                name = f'{kind}-{monitor}'
                self.open(name)
                if args is None:
                    self.ipc('scratchpad', 'move', name)
                elif args:
                    self.node(name, *args)
        for name, workspace, *args in (('c1', 'laptop/code'), ('c2', 'desk/code'), ('full-1', 'side/full', '-t', 'fullscreen'), ('g1', 'tv/game')):
            self.ipc('subspace', '-f', workspace)
            self.open(name)
            if args:
                self.node(name, *args)
        for monitor, workspace in PLACES.items():
            self.ipc('subspace', '-f', f'{monitor}/{workspace}')

    def do(self, steps):
        """`!` before a step of the user: only with a dock."""
        for step in filter(None, steps.split('; ')):
            word, *args = step.lstrip('!').split()
            if self.docks or word in ('open', 'close', 'node', 'ask', 'least', 'show', 'maximize', 'restore', 'lock', 'unlock') and step[0] != '!':
                getattr(self, {'with': 'with_'}.get(word, word))(*args)

    def says(self):
        self.settle()
        state = self.state()
        names = {w['id']: w['app_id'] for w in state.windows.values()}
        tiled = {w['id'] for w in state.windows.values() if w['state'] == 'tiled' and not w['fullscreen']}  # none covers another one

        def flat(prefix, value):
            if isinstance(value, dict):
                return {k: v for key, inner in value.items() for k, v in flat(f'{prefix}{key}.', inner).items()}
            return {prefix[:-1]: [names[v] for v in value if v not in tiled] if prefix.endswith('stack.') else value}
        found = {}
        for monitor in state.monitors.values():
            if monitor['name'] in HERE:
                found |= flat(f'{monitor["name"]}.', monitor)
        for window in state.windows.values():
            found |= flat(f'{window["app_id"]}.', window | {'identifier': bool(window['identifier']), 'pid': bool(window['pid'])})
        for space in state.subspaces.values():
            found |= flat(f'subspace {space["name"]}#{space["id"]}.', space)
        return found | flat('focus.', state.focus | {'window': names.get(state.focus['window'])}) \
            | {'locked': state.session['locked'], 'errors': str(state.session['config']['errors'])}


ALL = 'come laptop desk side tv'
HOME = 'node a-laptop -f'
ROWS = [
    ('the newest one', 'go 1; come tv'),
    ('two, in the other order', 'go 2; come tv side'),
    ('three', 'go 3; come side tv desk'),
    ('all', f'go 4; {ALL}'),
    ('all, in another order: the focus is on the first one', f'go 4; come tv side desk laptop; focus tv x-tv; {HOME}'),
    ('one by one, the laptop first', 'go 1; come laptop; go 2; come laptop desk; go 3; come desk laptop side; go 4; ' + ALL),
    ('one that is too large for the other monitor, and whose client rounds its size, twice',
     'open n2 web; node n2 -t floating; node n2 -z right 1301 0; go 3; come desk side tv; go 3; come desk side tv; close n2'),
    ('an X11 window that asks for the box that it has, while its monitor is away: the box at home stays',
     'open x2 web; node x2 -t floating; least x2 50 50; ask x2 100 50 1700 900; go 3; !show laptop/web; !ask x2; !show laptop/mail; come desk side tv; node x2 -f'),
    ('and one that sets its hints again', 'go 3; !least x2 50 50; come desk side tv; node x2 -f'),
    ('and one whose least size does not fit the other monitor', 'go 3; !least x2 1500 850; come desk side tv; node x2 -f'),
    ('which then asks for the box that it has', 'least x2 1500 850; go 3; !show laptop/web; !ask x2; !show laptop/mail; come desk side tv; node x2 -f'),
    ('or sets one that is also larger than the box at home', 'go 3; least x2 1800 950; come desk side tv; node x2 -f'),
    ('a pseudo-tiled window has the size that its client drew', 'close x2; open n2 web; node n2 -t floating; box n2 1762 216 956 648; node n2 -z right -405 0; box n2 1762 216 548 648; '
     'node n2 -t pseudo_tiled; box n2 2638 540 548 540; close n2'),
    ('one whose middle is below its monitor, and it was fullscreen since then',
     'open n2 web; node n2 -t floating; node n2 -z bottom 0 3000; go 3; come desk side tv; node n2 -t fullscreen; node n2 -t fullscreen; close n2'),
    ('one with odd numbers partly outside, twice', 'open n2 web; node n2 -t floating; node n2 -z right 101 0; node n2 -v 333 -217; go 3; at n2 laptop/web hidden; '
     '!show laptop/web; at n2 laptop/web; !show laptop/mail; come desk side tv; go 3; come desk side tv; close n2'),
    ('other ports', 'go 3; come tv@DP-1 desk@DP-2 side@HDMI-A-1; go 4; ' + ALL),
    ('other sizes', 'go 4; modes other; come desk laptop tv side; go 4; modes here; ' + ALL),
    ('other sizes for two of them', 'go 2; modes other; come tv side; go 2; modes here; come side tv'),
    ('in one turn', 'blink; blink'),
    ('each list is a chain, and the way back is the same',
     'ring laptop mail code; go 1; ring side chat full game; ring laptop mail code film; go 1; ring desk web code game; '
     'ring laptop mail code film full; go 1; ring laptop mail code web code film full; come desk; ring desk web code game; '
     'ring laptop mail code film full; come side; ring side chat full game; come tv; ring tv film game; ring laptop mail code'),
    ('the monitor with the focus goes: its windows are hidden on the primary, not on the monitor beside it',
     f'node f-tv -f; go 1; at a-tv laptop/film hidden; at f-tv laptop/film hidden; at a-laptop laptop/mail; come tv; at f-tv tv/film; {HOME}'),
    ('any monitor is the primary, not the first one or the one with the focus',
     f'off laptop side; !monitor desk; at full-1 tv/full hidden; on side laptop; {HOME}'),
    ('a floating one in a corner is inside the smaller monitor', f'node f-desk -v 900 450; go 3; at f-desk laptop/web hidden; come desk side tv; node f-desk -v -900 -450; {HOME}'),
    ('the primary goes: they are on the next one', f'off laptop; !monitor desk; go 1; at a-tv desk/film hidden; come tv; on laptop; {HOME}'),
    ('a workspace of that monitor alone waits',
     f'node a-side -f; go 2; at a-side -/chat hidden; open w1; refused subspace -f chat; refused monitor -f side; close w1; come side tv; at a-side side/chat; {HOME}'),
    ('a blank monitor keeps the focus', f'go 2; come beam side; !monitor DP-9; go 1; at a-side -/chat hidden; refused subspace -f chat; focus DP-9; go 1; come side tv; {HOME}'),
    ('two parts of a workspace are side by side, and the one with the same name has its id',
     'show desk/code laptop/code; go 3; at c1 laptop/code; at c2 laptop/code; beside c1 c2; !show laptop/mail; at c2 laptop/code hidden; '
     '!show code; beside c1 c2; !show laptop/mail; !by_id c2; focus laptop c2; refused subspace -f 0xffffff; !show laptop/code; '
     'come desk side tv; at c1 laptop/code; at c2 desk/code; show desk/web laptop/mail'),
    ('a maximized one of two parts that are side by side fills the monitor, also when it is hidden',
     'show desk/code laptop/code; go 3; !node c1 -t maximized; box c1 0 0 1280 720; !show laptop/mail; box c1 0 0 1280 720; !show laptop/code; box c1 0 0 1280 720; '
     '!node c1 -t maximized; beside c1 c2; come desk side tv; show desk/web laptop/mail'),
    ('a guest with the focus goes home', f'go 3; !show laptop/full; focus laptop full-1; come desk side tv; focus laptop a-laptop; at full-1 side/full hidden'),
    ('locked', f'lock; go 4; {ALL}; unlock'),
    ('the lock comes with one monitor', 'go 3; lock; come tv desk side; unlock'),
    ('a window opens on the one that stays', 'go 3; open n1; come desk side tv'),
    ('it closes', 'go 3; close n1; come tv side desk'),
    ('a window closes that is away', 'go 3; close b-desk; come desk side tv'),
    ('a tiled one floats and tiles again', 'go 3; node a-desk -t floating; node a-desk -t tiled; come side desk tv'),
    ('a maximized one', 'maximize f-desk; go 3; at f-desk laptop/web hidden; come desk side tv; node f-desk -w laptop/mail; '
     'at f-desk laptop/mail; node f-desk -w desk/web'),
    ('it has its box from before', 'go 3; restore f-desk; at f-desk laptop/web hidden; come desk side tv'),
    ('a window goes to another workspace', 'go 3; node a-tv -w web; come tv desk side'),
    ('a sticky window on another subspace', 'show desk/code laptop/mail; go 3; come desk side tv; show desk/web laptop/mail'),
    ('a sticky one on a workspace with two parts', 'show desk/code laptop/code; go 3; come desk side tv; go 4; ' + ALL),
    ('sticky on the part of the laptop', 'node s-laptop -w desk/code; show desk/web laptop/mail; go 3; come desk side tv'),
    ('disabled', 'off tv side desk; on desk side tv'),
    ('disabled, the laptop too', f'off laptop desk; off side; on laptop side desk; {HOME}'),
    ('the lid closes, then the dock goes', f'modes auto; off laptop; go 3; {ALL[:4]} desk side tv; on laptop; modes here; {HOME}'),
    ('the last one goes, and the lid opens', f'off laptop; go 3; on laptop; at a-desk laptop/web hidden; focus laptop a-laptop; come desk side tv; {HOME}'),
]
# Only the one with a dock does these, so the two are not the same any more.
ALONE = [
    ('a sticky window from a third monitor stays on the first of two parts, and there when it is sticky no more',
     'show laptop/code desk/code; go 3; with s-tv c1; node c2 -f; focus laptop c2; with s-tv c1; go 1; come laptop; with s-tv c1; '
     'focus laptop c2; node s-tv -f; focus laptop s-tv; with s-tv c1; node c2 -f; focus laptop c2; node s-tv -g sticky=off; '
     'with s-tv c1; focus laptop c2; node s-tv -f; focus laptop s-tv; show laptop/mail; at s-tv laptop/code hidden; come desk side tv; '
     'at s-tv laptop/code hidden; at c2 desk/code'),
    ('a monitor without a name in the config is called as its connector',
     'go 1; come beam; monitor DP-9; focus DP-9; go 1; come beam@DP-8; monitor DP-8; focus DP-8; go 1; come tv'),
    ('the client takes another size on the other monitor: it keeps that at home, around the same centre',
     'open n2 web; node n2 -t floating; size n2 952 644; box n2 1762 216 956 648; go 3; size n2 800 600; box n2 238 58 804 604; come desk side tv; '
     'box n2 1838 238 804 604'),
    ('also a sticky one', 'node n2 -g sticky=on; go 3; size n2 640 480; come desk side tv; box n2 1918 298 644 484; node n2 -g sticky=off'),
    ('also when no monitor is left after that',
     'go 3; size n2 480 400; go 1; come desk laptop side tv; box n2 1998 338 484 404; close n2; go 4; ' + ALL),
    ('a client that only rounds the smaller size of the other monitor has its own one at home',
     'open n3 web; node n3 -t floating; box n3 1762 216 956 648; size n3 1800 1000; box n3 1338 38 1804 1004; go 3; box n3 2 0 1276 720; '
     'come desk side tv; box n3 1338 38 1804 1004; close n3'),
    ('a client that answers a resize when no monitor is left: the window stays where it was, not on the first one of its list',
     'open n4 web; node n4 -t floating; go 3; node n4 -v 100 50; hold n4; node n4 -z right -48 0; box n4 262 86 908 648; go 1; let n4; come laptop; box n4 262 86 908 648; '
     'come desk side tv; close n4'),
    ('also when one is left that its workspace does not go to',
     'open n5 game; node n5 -t floating; go 2; node n5 -v 100 50; hold n5; node n5 -z right -48 0; box n5 2022 374 588 432; go 1; let n5; come desk; box n5 2022 374 588 432; '
     'come side tv; close n5'),
    ('a size that the client takes as it gets the focus is its own one',
     'open n3 web; node n3 -t floating; box n3 1762 216 956 648; go 3; node a-laptop -f; take n3 800 600 n3; box n3 238 58 804 604; '
     'come desk side tv; box n3 1838 238 804 604'),
    ('also as it loses the focus', 'go 3; node n3 -f; take n3 640 480 a-laptop; come desk side tv; box n3 1918 298 644 484'),
    ('also a sticky one that answers the focus', 'node n3 -g sticky=on; go 3; node a-laptop -f; take n3 480 400 n3; come desk side tv; '
     'box n3 1998 338 484 404; close n3'),
    ('a floating window goes to the part under its centre',
     'show laptop/code desk/code; go 3; come side; beside c1 c2; drag f-side laptop; with f-side c1; drag f-side side; node f-side -v -2560 0; '
     'with f-side c2; drag f-side side; go 1; come desk side tv'),
    ('a window goes to a monitor that now has the place of one that is off',
     'show desk/web laptop/mail; modes auto; off laptop; drag f-side desk; at f-side desk/web; on laptop; modes here'),
    ('a window that the user drags to another monitor stays there',
     'show desk/web laptop/mail; go 2; node f-desk -v -1280 0; at f-desk laptop/mail; come side tv; at f-desk laptop/mail; go 3; come desk; '
     'at f-desk laptop/mail'),
]


def compare(real, reference, *but):
    """What stays wrong, without the lines that have one of these words."""
    end = time.monotonic() + HANG
    while True:
        got, want = real.says(), reference.says()
        wrong = [f'{key}: {got.get(key, "-")}, not {want.get(key, "-")}' for key in sorted(got | want) if got.get(key, '-') != want.get(key, '-')]
        wrong = [line for line in wrong if not any(word in line for word in but)]
        if not wrong or time.monotonic() > end:
            return wrong


def start(real, reference):
    for session in real, reference:
        session.come('desk', 'side', 'tv')
        session.x11_display()
        session.fill()
    if wrong := compare(real, reference):
        raise AssertionError('the start:\n    ' + '\n    '.join(wrong))


def table(real, reference):
    failures = []
    for what, steps in share(ROWS + ALONE):
        both = (what, steps) in ROWS
        try:
            for session in (real, reference) if both else [real]:
                session.do(f'{HOME}; {steps}')
            wrong = both and compare(real, reference)
        except (AssertionError, Failed) as error:
            raise AssertionError('\n'.join([*failures, f'{what} ({steps}): {error}'])) from error
        if wrong:
            failures.append(f'{what} ({steps}):\n    ' + '\n    '.join(wrong))
    assert not failures, '\n'.join(failures)


class Walk:
    """Random steps. The laptop is the oldest one, and has the focus at each comparison: a window that gets it is raised."""
    HOMES = {'mail': 'laptop', 'web': 'desk', 'chat': 'side', 'film': 'tv', 'full': 'side', 'game': 'tv'}
    SHOWN = ('desk/web', 'desk/code', 'side/chat', 'side/full', 'tv/film', 'tv/game', 'laptop/mail')

    def __init__(self, sessions, seed):
        self.sessions, self.random, self.steps, self.new = sessions, random.Random(seed), [], 0
        self.plugged = ['laptop', 'desk', 'side', 'tv']

    def do(self, step):
        self.steps.append(step)
        for session in self.sessions:
            session.do(step)

    def user(self, away):
        """Away: only what does not depend on the size of the monitor, or on where a window is for now."""
        chance, choice = self.random.random, self.random.choice
        windows = {w['app_id']: w for w in self.sessions[1].state().windows.values() if w['state'] != 'scratchpad'}
        calm = sorted(name for name, w in windows.items() if 'sticky' not in w['flags'] and name != 'a-laptop')
        there = [name for name, monitor in self.HOMES.items() if monitor in self.plugged or name == 'chat']  # it waits
        a = choice(calm)
        tiled = [name for name in calm if windows[name]['state'] == 'tiled' and not windows[name]['fullscreen']]
        steps = [f'node {a} -w {choice(there)}', f'node {a} -l {choice(("above", "normal", "below"))}', f'node {a} -t fullscreen',
                 f'node {a} -g {choice(("marked", "protected", "minimized"))}={choice(("on", "off"))}',
                 'show ' + choice([place for place in self.SHOWN if place.split('/')[0] in self.plugged])]
        if len(calm) > 10:
            steps += [f'close {a}'] * 2
        if not away:
            steps += [f'node {a} -t {choice(("tiled", "floating", "pseudo_tiled"))}', 'show laptop/code',
                      f'node {choice(sorted(windows.keys() - set(calm) - {"a-laptop"}))} -w {choice(self.SHOWN)}']
            if len(tiled) > 1:
                steps.append('node {} -s {}'.format(*self.random.sample(tiled, 2)))
        if chance() < 0.3:
            self.new += 1
            steps = [f'open r{self.new} {choice(there)}']
        self.do(choice(steps))

    def round(self):
        for _ in range(self.random.randint(0, 2)):
            self.user(False)
        self.do(f'show laptop/mail; {HOME}')
        count, kind = self.random.randint(1, 4), self.random.random()
        some = self.random.sample(self.plugged[-min(count, 3):], min(count, 3))
        if kind < 0.1:
            self.do('blink')
        elif kind < 0.25:
            self.do(f'off {" ".join(some)}; on {" ".join(reversed(some))}')
        else:
            self.dock(count, other=kind < 0.45, locked=kind > 0.85)
        self.same()
        if self.plugged[0] != 'laptop':
            self.plugged.sort(key=list(HERE).index)
            self.do(f'go 4; come {" ".join(self.plugged)}')
            self.same()

    def dock(self, count, other, locked):
        self.do(('lock; ' if locked else '') + f'go {count}' + ('; modes other' if other else ''))
        back, self.plugged = self.plugged[-count:], self.plugged[:-count]
        for _ in range(0 if other or locked or not self.plugged else self.random.randint(0, 3)):
            self.user(True)
        self.random.shuffle(back)
        ports = self.random.sample(['@DP-5', '@DP-6', '@DP-7', '@eDP-2'], count) if self.random.random() < 0.3 else [''] * count
        self.do('come ' + ' '.join(map(''.join, zip(back, ports))) + ('; modes here' if other else '') + ('; unlock' if locked else ''))
        self.plugged += back

    def same(self):
        self.do(f'show laptop/mail; {HOME}')
        # The port can be another one, and a monitor that had the focus for a moment raised a window.
        if wrong := compare(*self.sessions, '.connector', '.stack'):
            raise AssertionError('\n    '.join(wrong))


def main():
    with Desk(True) as real, Desk(False) as reference:
        start(real, reference)
        if len(sys.argv) == 1:
            table(real, reference)
            return
        walk = Walk((real, reference), int(sys.argv[1]))
        try:
            for _ in range(int((sys.argv[2:] or [12])[0])):
                walk.round()
        except (AssertionError, Failed) as error:
            raise AssertionError(f'seed {sys.argv[1]}: {"; ".join(walk.steps)}\n    {error}') from error


if __name__ == '__main__':
    main()
