#!/usr/bin/env python3
"""Random steps on a live shale. After each step, for each window of a client that lives:
shale lists it exactly once, it has what its rule and the user gave it, the focus is on a window on a
monitor or on none, a window that somebody records goes on drawing, and a client of the event stream knows
what the queries say. At the end every window can still
get the focus. A scene in which nothing changes draws no frame, also in the overview, under the move hints, with
a mirror and while it is locked. Many steps run while three fingers pull another workspace in.

random_session.py SEED [STEPS]; a failure prints the steps and the seed. SHALE_CHECK_MODEL makes shale
check its own model after each command, and the sanitizer build stops at the first memory error."""
import os
import random
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, Session  # noqa: E402
from stream import Stream  # noqa: E402

SEED = int(os.environ.get('RANDOM_SEED') or sys.argv[1])
STEPS = int(sys.argv[2]) if len(sys.argv) > 2 else 150
MAX_WINDOWS = 7
# The release build has no touchpad.
SHIMS = [os.environ[name] for name in ('FAKE_EDID_SO', 'FAKE_INPUT_SO') if name in os.environ]
# A walk has empty cells or recordings: they give windows a width at which Mesa crashes (docs/known-issues.md).
CELLS = SEED % 2 == 0
# The name of a window starts with its kind, and the rule goes by the name.
RULES = {
    'plain': {},
    'glass': {'opacity': 0.5, 'corner': 9, 'border': 'off'},
    'top': {'layer': 'above', 'marked': True, 'corner': 3},
    'dark': {'hidden': True},
    'pad': {'state': 'scratch', 'layer': 'below', 'border': 'off', 'opacity': 0.7},
}
# As fake_edid.so reads them. One is longer than most: 128 bytes did not hold it (shale-abk6.5).
MONITORS = ['DP-1 Acme One 1', f'DP-2 {"Long" * 15} {"Name" * 15} {"2" * 30}', 'DP-3 Acme Three 3', 'DP-4 Acme Four 4']


def covers(box, x, y):
    return box['x'] <= x < box['x'] + box['width'] and box['y'] <= y < box['y'] + box['height']


def lua(value):
    return f'"{value}"' if isinstance(value, str) else str(value).lower()


CONFIG = 'config("gestures.follow", true)\n' + '\n'.join('rule("%s-*", {%s})' % (kind, ', '.join(f'{k} = {lua(v)}' for k, v in rule.items()))
                   for kind, rule in RULES.items() if rule)
# The third one is smaller than the others, as a laptop beside a dock.
CONFIG += ''.join('\nmonitor("%s", {mode = "1280x720@60", scale = %s})' % (':'.join(m.split()[1:]), scale)
                  for m, scale in zip(MONITORS, (1, 1, 1.5, 1)))
CONFIG += '''
command("hide", function(args)
    shale.run("node", args[1], "-g", "hidden")
    return shale.get("window")[tonumber(args[1])].app_id
end)
command("hide_later", function(args)
    shale.after(10, function() shale.run("lua", "hide", args[1]) end)
    return shale.get("window")[tonumber(args[1])].app_id
end)'''
PORTS = [m.split()[0] for m in MONITORS]
# No line names the fourth monitor: it is blank.
FIRST_LINES = [(name, [(port, 'any') for port in PORTS[:3]]) for name in '12']


def workspaces(lines):
    """The Lua lines for each workspace and its lists of monitors. A list can start with "each"."""
    text = ''
    for name, lists in lines:
        texts = ['each("external"%s)' % ''.join(f', "{s}"' for s in monitors[1:]) if monitors[0] == 'each' else
                 '{%s}' % ', '.join(f'"{s}"' for s in monitors) for monitors in lists]
        text += f'\nworkspace("{name}", {", ".join(texts)})'
    return text


class Window:
    def __init__(self, name, client):
        rule = RULES[name.split('-')[0]]
        self.name = name
        self.client = client
        self.in_scratchpad = rule.get('state') == 'scratch'
        flags = {flag for flag in ('marked', 'hidden') if rule.get(flag)}
        self.flags = flags | ({'borderless'} if rule.get('border') == 'off' else set())
        self.layer = rule.get('layer', 'normal')
        self.opacity = rule.get('opacity', 1.0)
        self.corner = rule.get('corner', 0)


class Walk:
    def __init__(self, session, rng, touchpad):
        self.session = session
        self.touchpad = touchpad
        self.rng = rng
        self.windows = {}
        self.opened = 0
        self.plugged = [MONITORS[0]]
        self.locker = None
        self.loads = 1  # of the config
        self.recorder = None
        self.lister = session.client()
        self.recorded = []
        self.stream = Stream(session)
        self.route = random.Random(SEED)  # its own, so that the steps of a seed stay the same
        session.watch(self.stream.socket, self.stream.catch_up)

    # --- what shale says
    def listed(self):
        return self.session.query('--windows')

    def ids(self):
        return {w['app_id']: w['id'] for w in self.listed()}

    def monitors(self):
        return [m for m in self.session.query('-M', '--json') if m['enabled']]

    def shown(self):
        """The windows that shale must list."""
        return sorted(w.name for w in self.windows.values() if not w.in_scratchpad)

    def pick(self):
        """A window outside the scratchpad, and its id."""
        name = self.rng.choice(self.shown())
        return self.windows[name], self.ids()[name]

    def subspace(self):
        """Of a window by its id, which also finds the guest of another monitor, or of a monitor by its name."""
        ids = [w['subspace']['id'] for w in self.listed()]
        if ids and self.rng.random() < 0.5:
            return self.rng.choice(ids)
        if self.rng.random() < 0.3:  # also one that nobody opened so far
            return self.rng.choice(self.session.ipc('query', '--subspaces').split())
        monitor = self.monitor()
        names = monitor != 'none' and self.session.ipc('query', '--subspaces', '-m', monitor).split() or ['none']  # it can be blank
        return f'{monitor}/{self.rng.choice(names)}'

    def monitor(self):
        """Any monitor, also one that waits for its monitor."""
        return self.rng.choice(self.session.query('-M', '--json') or [{'name': 'none'}])['name']

    def ipc(self, *args):
        """Over the old socket, or over the stream, where a window goes by its own id."""
        self.stream.catch_up()
        ids = {hex(w['node']): str(w['id']) for w in self.stream.windows.values() if w['node']}
        by_stream = self.route.random() < 0.5
        if not by_stream or args[0] == 'node' and args[1] not in ids:  # the stream does not have it yet
            return self.session.ipc(*args)
        if args[0] == 'node':
            args = [ids.get(arg, arg) for arg in args]
        done = self.stream.do(*args)
        if not done['ok']:
            raise Failed(f"{args}: {done['error']}")
        return done['output']

    def try_ipc(self, *args):
        """A refusal is an answer too: the rules after the step hold in both cases."""
        try:
            self.ipc(*args)
        except Failed:
            return False
        return True

    def fingers(self, *lines):
        os.write(self.touchpad, ''.join(line + '\n' for line in lines).encode())
        self.session.ipc('query', '-M')  # shale has read them

    def swipe(self):
        """Often three fingers pull another workspace in while a step runs. The release returns it, or takes it."""
        if len(SHIMS) < 2 or self.route.random() < 0.5:
            return False
        self.fingers('swipe begin 3', f'swipe update {self.route.choice((-900, -500, 100, 900))} 0 100')
        return True

    # --- the rules
    def draw_recorded(self):
        """Before a step. A step that hides the window must not take the answer away (shale-abk6.11), also not
        from a client that waits for each frame with FIFO."""
        for window in self.recorded:
            window.client(*(['flip', window.name, '3'] if self.opened % 2 else ['draw', window.name]))
        return list(self.recorded)

    def check_recorded(self, drawn):
        self.recorded = [w for w in self.recorded if w.name in self.windows and not self.locker]
        for w in [w for w in drawn if w in self.recorded]:
            self.session.wait(lambda name=w.name, client=w.client: client.take(f'frame {name}'),
                              f'a frame of {w.name}, which is recorded')

    def check(self):
        names = self.shown()
        try:
            # Xwayland and a killed client tell shale a little later.
            self.session.wait(lambda: sorted(w['app_id'] for w in self.listed()) == names, 'the windows')
        except AssertionError as error:
            raise AssertionError(f'{error}: shale lists {sorted(self.ids())}, not {names}') from None
        listed = self.listed()
        monitors = {m['connector'] for m in self.monitors()}
        focused = [w for w in listed if w['focused']]
        assert len(focused) <= 1, f'two windows have the focus: {focused}'
        for w in focused:
            assert w['visible'] and self.on_screen(w), f'the focus is on a window that is not shown: {w}'
        assert len(monitors) == len(self.plugged), f'{monitors} for {self.plugged}'
        for w in listed:
            self.check_traits(self.windows[w['app_id']], w['id'])
        # A turn between a query and the look at the stream makes them differ once.
        self.session.wait(lambda: any(self.stream_says() == self.queries_say() for _ in range(3)), lambda: 'the stream to have '
                          + ' '.join(f'{want}, not {has}' for want, has in zip(self.queries_say(), self.stream_says()) if want != has))

    def queries_say(self):
        """What the stream has too, in its words."""
        listed = self.session.query('-M', '--json')
        live = {m['id'] for m in listed if m['enabled']}
        monitors = {int(m['id'], 16): (m['connector'], m['rectangle'], m['content_rectangle'], m['scale'], m['transform'],
                                     m['primary'])
                   for m in listed if m['enabled']}
        windows = {}
        focus = None
        for w in self.listed():
            windows[w['app_id']] = (w['id'], w['title'], w['state'], w['layer'], w['visible'], w['rectangle'],
                                    w['subspace']['name'], w['monitor']['id'] if w['monitor'] and w['monitor']['id'] in live else None)
            focus = w['app_id'] if w['focused'] else focus
        scratch = sorted(w.name for w in self.windows.values() if w.in_scratchpad)
        self.lister.events.clear()
        self.lister('list')
        identifiers = sorted(self.lister.events)
        # With no monitor at all, none has the focus.
        focused = (self.session.query('-M', '-m', 'focused', '--json') or [{'id': '0x0'}])[0]
        subspaces = {int(m['id'], 16): self.session.ipc('query', '--subspaces', '-m', m['name']).split()
                    for m in listed if m['enabled']}
        subspaces = {monitor: names for monitor, names in subspaces.items() if names}  # the others are blank
        on_focused = int(focused['id'], 16) in subspaces and self.session.ipc('query', '--subspaces', '-w', 'focused').strip()
        assert focused['id'] in live or not live, f'the focus is on {focused}, a monitor that is away'
        focused = (focused['id'], on_focused or None) if focused['id'] in live else None
        session = {'locked': self.locker is not None, 'idle': None, 'chord': None,
                   'config': {'loads': self.loads, 'errors': [], 'error_count': 0}}
        return monitors, subspaces, windows, scratch, focus, focused, session, identifiers

    def stream_says(self):
        self.stream.catch_up()

        def ref(number):
            return None if number is None else hex(number)
        monitors = {s['id']: (s['connector'], s['box'], s['area'], s['scale'], s['transform'], s['primary'])
                   for s in self.stream.monitors.values() if s['connected']}
        windows = {w['app_id']: (ref(w['node']), w['title'], 'fullscreen' if w['fullscreen'] else w['mode'], w['layer'],
                                 w['visible'], w['box'],
                                 self.stream.subspaces[str(w['subspace'])]['name'], ref(w['monitor']))
                   for w in self.stream.windows.values() if w['mode'] != 'scratch'}
        scratch = sorted(w['app_id'] for w in self.stream.windows.values() if w['mode'] == 'scratch')
        focus = self.stream.focus
        window = self.stream.windows[str(focus['window'])]['app_id'] if focus['window'] else None
        subspaces = {}
        for s in sorted(self.stream.subspaces.values(), key=lambda s: s['order']):
            assert str(s['workspace']) in self.stream.workspaces, s
            if s['monitor']:
                subspaces.setdefault(s['monitor'], []).append(s['name'])
        shown = {(s['monitor'], s['workspace']) for s in self.stream.subspaces.values() if s['shown']}
        assert sorted(monitor for monitor, _ in shown) == sorted(subspaces), f'the shown workspaces are {shown}'
        for s in self.stream.subspaces.values():  # all parts of a workspace that are on its monitor
            assert s['shown'] == ((s['monitor'], s['workspace']) in shown), (s, shown)
        subspace = self.stream.subspaces[str(focus['subspace'])]['name'] if focus['subspace'] else None
        focused = (hex(focus['monitor']), subspace) if focus['monitor'] else None
        identifiers = sorted(f"listed {w['app_id']} {w['identifier']}" for w in self.stream.windows.values()
                             if w['identifier'] or w['mode'] != 'scratch')
        return monitors, subspaces, windows, scratch, window, focused, self.stream.session, identifiers

    def check_rest(self, scene):
        """Nothing changes, so shale draws no frame: a loop would draw on in each tenth of a second."""
        end = time.monotonic() + 5
        frames = None
        while frames != (now := [self.session.query('--perf')['frames'],
                                 [m.get('mirror_frames') for m in self.session.query('-M', '--json')]]):
            assert time.monotonic() < end, f'shale does not stop drawing: {scene}'
            frames = now
            time.sleep(.1)

    def on_screen(self, window):
        return window['monitor'] is not None and any(m['id'] == window['monitor']['id'] for m in self.monitors())

    def check_traits(self, window, node):
        root = self.session.query('-T', '-n', node)['root']
        got = (set(root['flags']) - {'urgent'}, root['layer'], root['effects']['opacity'])
        want = (window.flags, window.layer, window.opacity)
        assert got == want, f'{window.name} has {got}, not {want}'
        # A fullscreen window and one that fills a monocle subspace have square corners.
        assert root['effects']['corner'] in (window.corner, 0), f'{window.name}: {root["effects"]}, not {window.corner}'

    # --- the steps; one that has nothing to act on returns False
    def open(self):
        if len(self.windows) == MAX_WINDOWS:
            return False
        self.opened += 1
        name = f'{self.rng.choice(list(RULES))}-{self.opened}'
        program = self.rng.choice(['WAYLAND_CLIENT_BIN', 'X11_TEST_CLIENT_BIN'])
        # A client can have two windows.
        clients = [w.client for w in self.windows.values() if w.client.program == program]
        if clients and self.rng.random() < 0.3:
            client = self.rng.choice(clients)
        else:
            client = self.session.client(program)
        client('open', name, *self.rng.choice([[], ['fixed']]))
        self.windows[name] = Window(name, client)
        return name

    def close(self):
        if not self.windows:
            return False
        window = self.rng.choice(list(self.windows.values()))
        if not window.in_scratchpad and self.rng.random() < 0.5:
            self.ipc('node', self.ids()[window.name], '-c')
            self.session.wait(lambda: window.client.take(f'closed {window.name}'), 'the client to close')
        else:
            window.client('close', window.name)
        del self.windows[window.name]
        return window.name

    def kill(self):
        if not self.windows:
            return False
        client = self.rng.choice(list(self.windows.values())).client
        client.kill()
        gone = [w.name for w in self.windows.values() if w.client is client]
        for name in gone:
            del self.windows[name]
        return gone

    def move(self):
        if not self.shown():
            return False
        window, node = self.pick()
        _, other = self.pick()
        command = self.rng.choice([
            ('-w', self.subspace()), ('-m', self.monitor()), ('-s', other), ('-n', other),
            ('-C', self.rng.choice(['forward', 'backward'])),
            ('-D', other, self.rng.choice(['center', 'east', 'north'])),
            ('-v', self.rng.choice(['west', 'east', 'north', 'south'])),
            ('-t', self.rng.choice(['tiled', 'floating', 'fullscreen', 'pseudo_tiled']))])
        self.try_ipc('node', node, *command)
        return window.name, command

    def empty_cells(self):
        """Of the focused subspace. A preselected space counts too."""
        def leaves(node):
            children = [node[k] for k in ('first_child', 'second_child') if node.get(k)]
            return [leaf for child in children for leaf in leaves(child)] if children else [node]
        root = self.session.query('-T')['root']
        return [leaf['id'] for leaf in leaves(root) if not leaf['client']] if root else []

    def cells(self):
        """Empty cells come, and a window goes to one, or they swap, or one gets the focus."""
        if not CELLS or not self.shown():
            return False
        window, node = self.pick()
        commands = [('node', '-i'), ('subspace', self.subspace(), '--add-void', node), ('node', node, '--split', 'east', '3'),
                    ('node', node, '-p', self.rng.choice(['west', 'south']))]
        if empty := self.empty_cells():
            cell = self.rng.choice(empty)
            commands += [('node', node, '-s', cell), ('node', node, '-n', cell), ('node', cell, '-f')] * 2
        command = self.rng.choice(commands)
        self.try_ipc(*command)
        return window.name, command

    def hide(self):
        if not self.shown():
            return False
        window, node = self.pick()
        self.ipc('node', node, '-g', 'hidden')
        window.flags ^= {'hidden'}
        return window.name

    def stick(self):
        """A sticky window is on each subspace of its monitor, and also there when that monitor goes and comes back."""
        if not self.shown():
            return False
        window, node = self.pick()
        self.ipc('node', node, '-g', 'sticky=on')
        window.flags |= {'sticky'}
        monitor = next(w for w in self.listed() if w['id'] == node)['monitor']
        monitor = monitor and monitor['name']  # none for a workspace that nobody opened so far
        for name in self.session.ipc('query', '--subspaces', '-m', monitor).split() if monitor else ():
            if self.try_ipc('subspace', f'{monitor}/{name}', '-f'):
                self.check()
                w = next(w for w in self.listed() if w['id'] == node)
                hidden = 'hidden' in window.flags or w['state'] == 'fullscreen'
                assert hidden or w['visible'] and w['subspace']['name'] == name, f'{name} is shown without the sticky {w}'
        replugged = self.replug()
        self.ipc('node', node, '-g', 'sticky=off')
        window.flags -= {'sticky'}
        return window.name, replugged

    def command(self):
        """A Lua function hides a window or shows it again, at once or later."""
        if not self.shown():  # the stream can have no state yet
            return False
        self.stream.catch_up()
        ids = {w['app_id']: str(w['id']) for w in self.stream.windows.values() if w['app_id'] in self.shown()}
        if not ids:
            return False
        name = self.rng.choice(sorted(ids))
        command = self.rng.choice(['hide', 'hide_later'])
        assert self.ipc('lua', command, ids[name]) == name
        self.windows[name].flags ^= {'hidden'}
        hidden = 'hidden' in self.windows[name].flags
        self.session.wait(lambda: ('hidden' in self.stream.windows[ids[name]]['flags']) == hidden, command)
        return name, command

    def scratchpad(self):
        """Into the scratchpad, or out of it."""
        window = self.rng.choice(list(self.windows.values())) if self.windows else None
        if window is None or self.locker:
            return False
        if window.in_scratchpad:
            self.promote(window)
        elif self.focus_window(window):
            self.ipc('scratchpad', 'demote', window.name)
            window.in_scratchpad = True
        return window.name

    def promote(self, window):
        # A demoted window has its own name as profile, as one that opened there.
        # One that opened just now can still be on its way, and a toggle also hides.
        self.session.wait(lambda: self.try_ipc('scratchpad', 'toggle', window.name) and
                          self.try_ipc('scratchpad', 'promote', window.name), f'{window.name} in the scratchpad')
        window.in_scratchpad = False

    def focus(self):
        if not self.shown():
            return False
        window, _ = self.pick()
        self.focus_window(window)
        return window.name

    def check_refocus(self, window):
        """The window has the focus already, and the order of the windows is right: nothing to draw."""
        if CELLS:
            return  # the frames of empty cells are drawn again
        def perf():
            return self.session.query('--perf')
        for _ in range(5):  # on a busy machine a window can still draw its last change: that is not of the focus
            before = {'damage_px': None}
            while before['damage_px'] != (before := perf())['damage_px']:
                time.sleep(.1)
            self.ipc('node', self.ids()[window.name], '-f')
            time.sleep(.1)
            now = perf()
            self.stream.catch_up()
            drew = [self.stream.windows[id]['app_id'] for id, w in now['windows'].items() if w != before['windows'].get(id)]
            if not drew:
                break
        assert now['damage_px'] == before['damage_px'], (
            f'the focus for {window.name}, which has it, draws {now["damage_px"] - before["damage_px"]} pixels, '
            f'and {drew or "no window"} committed')

    def focus_window(self, window):
        """A window on a monitor gets the focus, and is shown when it was hidden. One of a missing monitor
        does not (shale-abk6.7), and none does while the session is locked. Only this shows a window:
        check() sees a hidden one that shale shows on its own."""
        node = self.ids()[window.name]
        self.try_ipc('node', node, '-f')
        w = next(w for w in self.listed() if w['id'] == node)
        if self.on_screen(w) and not self.locker:
            window.flags -= {'hidden'}
            assert w['focused'], f'{window.name} does not get the focus: {w}'
        return w['focused']

    def click(self):
        """In the middle of a window, if possible one with others there. The one that is in front gets the focus."""
        if self.locker or not self.windows:
            return False
        monitors = [monitor for monitor in self.stream.monitors.values() if monitor['connected']]
        spots = []
        for monitor in monitors:
            stack = [self.stream.windows[str(id)] for id in monitor['stack']]
            for box in [w['box'] for w in stack]:
                x, y = box['x'] + box['width'] // 2, box['y'] + box['height'] // 2
                there = [w for w in stack if covers(w['box'], x, y)]
                # A press on a border goes to the window below it.
                on_border = any(min(x - b['x'], b['x'] + b['width'] - 1 - x, y - b['y'], b['y'] + b['height'] - 1 - y) < 4
                                for b in (w['box'] for w in there))
                if covers(monitor['box'], x, y) and not on_border:
                    spots.append((x, y, there))
        if not spots:
            return False
        x, y, there = self.rng.choice([spot for spot in spots if len(spot[2]) > 1] or spots)
        left, top = (min(s['box'][at] for s in monitors) for at in 'xy')
        right, bottom = (max(s['box'][at] + s['box'][size] for s in monitors) for at, size in (('x', 'width'), ('y', 'height')))
        hand = self.session.client()
        hand('pointer', *map(str, (x - left, y - top, right - left, bottom - top)))
        hand('button', '272', '1')
        hand('button', '272', '0')
        hand.kill()
        self.stream.catch_up()
        names = [w['app_id'] for w in there]
        focus = self.stream.windows.get(str(self.stream.focus['window']))
        assert focus and focus['app_id'] == names[0], f'{names} are at {x},{y}, and the click went to {focus}'
        return names

    def subspaces(self):
        a, b = self.subspace(), self.subspace()
        command = self.rng.choice([(a, '-f'), (a, '-s', b), (a, '-l', 'next')])
        self.try_ipc('subspace', *command)
        return command

    def focus_monitor(self):
        """Any monitor gets the focus. On a blank one there is nothing for a command."""
        name = self.monitor()
        if self.try_ipc('monitor', name, '-f') and not self.session.ipc('query', '--subspaces', '-m', name).split():
            assert not self.try_ipc('node', '-i'), 'a blank monitor takes a receptacle'
            self.try_ipc('node', '-C', 'forward')
        return name

    def plug(self, monitor=None):
        missing = [m for m in MONITORS if m not in self.plugged]
        if not missing:
            return False
        monitor = monitor or self.rng.choice(missing)
        self.edid(monitor)
        self.plugged.append(monitor)
        self.session.signal(signal.SIGUSR2)
        return monitor

    def arrange(self):
        """The last monitor goes to the left of the others, where it is the primary, and back."""
        boxes = [(monitor['connector'], monitor['rectangle']) for monitor in self.monitors()]
        if len(boxes) < 2:
            return False
        name, box = boxes[-1]
        self.session.ipc('monitor', name, '--pos', f"{boxes[0][1]['x'] - box['width']},{box['y']}")
        self.check()
        for connector, box in boxes:  # all: a monitor without a set position gives way to the others
            self.session.ipc('monitor', connector, '--pos', f"{box['x']},{box['y']}")
        return name

    def edid(self, monitor):
        Path(self.session.env['FAKE_EDID']).write_text(monitor)

    def unplug(self):
        """The one that came last goes first. A scratchpad window that shows there goes along with the focus."""
        if not self.plugged:
            return False
        pad = next((w.name for w in self.windows.values() if w.in_scratchpad), None) if not self.locker else None
        if pad and len(self.plugged) > 1:
            names, last = [m['connector'] for m in self.monitors()], self.plugged[-1].split()[0]
            if last not in names:  # a release build has only HEADLESS-n: the newest one has the highest n
                last = max(names, key=lambda name: (len(name), name))
            self.session.ipc('monitor', last, '-f')
            self.ipc('scratchpad', 'toggle', pad)
            self.session.wait(lambda: self.has_focus(pad), f'the focus for {pad}')
        self.session.signal(signal.SIGHUP)
        gone = self.plugged.pop()
        if pad and self.plugged:
            self.session.wait(lambda: len(self.monitors()) == len(self.plugged), f'{gone} to go')
            assert self.has_focus(pad), f'{pad} lost the focus with {gone}: {self.stream.focus}'
            self.ipc('scratchpad', 'hide', pad)
        return gone

    def has_focus(self, name):
        self.stream.catch_up()
        focus = self.stream.windows.get(str(self.stream.focus['window']))
        return focus is not None and focus['app_id'] == name

    def places(self):
        """Where each window is on its monitor, which can have another position in the layout. Under a
        fullscreen window the tiled ones keep the size they had, also one that a layout would change, so
        there the rectangle does not count, and not on a hidden workspace (shale-abk6.10)."""
        listed = self.listed()
        full = {w['monitor']['id'] for w in listed if w['state'] == 'fullscreen' and w['monitor']}
        corners = {m['id']: m['rectangle'] for m in self.monitors()}
        places = {}
        for w in listed:
            box, corner = dict(w['rectangle']), corners.get(w['monitor'] and w['monitor']['id'])
            if corner:
                box['x'], box['y'] = box['x'] - corner['x'], box['y'] - corner['y']
            counts = corner and (w['state'] in ('floating', 'fullscreen')
                                 or w['visible'] and w['monitor']['id'] not in full)
            # A sticky window is on the whole workspace, and shale can name another part of it than before.
            subspace = w['subspace']['name' if 'sticky' in self.windows[w['app_id']].flags else 'id']
            places[w['app_id']] = (w['state'], subspace, w['monitor'] and w['monitor']['name'], w['visible'], counts and box)
        self.stream.catch_up()
        for m in self.monitors():
            places[m['connector']] = (self.session.ipc('query', '--subspaces', '-m', m['name']).split(), sorted(
                s['name'] for s in self.stream.subspaces.values() if s['monitor'] == int(m['id'], 16) and s['shown']))
        return places

    def replug(self):
        """Some monitors go, or all, and come back in any order: every window is where it was. So any monitor
        is the last one after it. The release build does not take a fake identity."""
        if not self.plugged or os.environ['BUNDLED']:
            return False
        if self.shown():  # so that it has a window
            self.try_ipc('node', self.pick()[1], '-m', self.plugged[-1].split()[0])
        self.check()
        # A client that draws another size than it was asked for moves its window a little. Its answer can wait behind
        # frames of the old size (FIFO). It draws a width in steps of 8, and the border is 2 wide. One on X11 has a size of its own.
        self.session.wait(lambda: all(0 <= w['rectangle'][k] - w['content_size'][k] < 12 for w in self.listed()
                                      if w['state'] == 'floating' and self.windows[w['app_id']].client.program == 'WAYLAND_CLIENT_BIN'
                                      for k in ('width', 'height')), 'the floating windows to draw')
        before = self.places()
        gone = []
        for _ in range(self.rng.randint(1, len(self.plugged))):
            gone.append(self.unplug())
            self.check()
        back = self.rng.sample(gone, len(gone))
        for monitor in back:
            self.plug(monitor)
            self.check()
        after = self.places()
        moved = {name: (before[name], after[name]) for name in before if before[name] != after[name]}
        assert not moved, f'not in their place after {gone} went and {back} came: {moved}'
        return gone, back

    def lines(self):
        """A reload with other subspaces: a part of the workspaces, each on some monitors, with what happens when one goes."""
        lines = []
        for name in self.rng.sample('1234', self.rng.randint(1, 4)):
            lists = [(port, *self.rng.choice([(), ('any',), tuple(self.rng.sample([p for p in PORTS if p != port], 2))]))
                     for port in self.rng.sample(PORTS, self.rng.randint(0, 3))]
            if not lists or self.rng.random() < 0.2:
                lists.append(self.rng.choice([('any',), ('each',), ('each', PORTS[0])]))
            if os.environ['BUNDLED']:  # no fake_edid.so, so no monitor has one of these ports
                lists = [monitors if monitors[0] == 'each' or 'any' in monitors else (*monitors, 'any') for monitors in lists]
            lines.append((name, lists))
        text = workspaces(lines)
        (self.session.path/'config/shale/init.lua').write_text('config("animation.profile", "none")\n' + CONFIG + text)
        self.reload()
        return text.split('\n')[1:]

    def workspace(self):
        """Shows all subspaces of a workspace at once."""
        name = self.rng.choice(self.session.query('-W', '--json'))['name']
        self.ipc('workspace', '-a', name)
        return name

    def record(self):
        """A window capture, frame after frame. A lock ends it."""
        names = [name for name in self.shown() if self.windows[name].client.program == 'WAYLAND_CLIENT_BIN'
                 and self.windows[name] not in self.recorded]
        if CELLS or self.locker or not names:
            return False
        self.recorder = self.recorder or self.session.client()
        name = self.rng.choice(names)
        self.recorder('capture', name)
        self.recorded.append(self.windows[name])
        return name

    def reload(self):
        self.session.signal(signal.SIGUSR1)
        self.loads += 1
        return True

    def lock(self):
        """Locks, or unlocks."""
        if self.locker:
            self.locker('unlock')
            self.locker.kill()
            self.locker = None
            return 'unlock'
        self.locker = self.session.client()
        self.locker('lock')
        self.session.wait(lambda: self.locker.take('locked'), 'the lock')
        return 'lock'

    def finish(self):
        """Every window is still there for the user: with a monitor, shown, it gets the focus."""
        if self.locker:
            self.lock()
        while self.plug():
            pass
        self.check()
        for window in list(self.windows.values()):
            if window.in_scratchpad:
                self.promote(window)
            assert self.focus_window(window), f'{window.name} is lost'
            self.check()
            self.check_refocus(window)
        self.check_rest('a subspace')
        source, mirror, *_ = (m['name'] for m in self.monitors())  # a release build has names of its own
        for scene, begin, end in (('the overview', ('overview', 'open'), ('overview', 'close')),
                                  ('a mirror', ('monitor', mirror, '--mirror', source),
                                   ('monitor', mirror, '--mirror', 'off'))):
            self.session.ipc(*begin)
            self.check_rest(scene)
            self.session.ipc(*end)
        if self.shown() and self.try_ipc('node', 'focused', '--chord'):
            self.check_rest('the move hints')
        self.lock()  # ends the move
        self.check_rest('a lock')
        self.lock()


STEP_WEIGHTS = {Walk.open: 6, Walk.close: 2, Walk.kill: 1, Walk.move: 8, Walk.cells: 5, Walk.hide: 2, Walk.stick: 2, Walk.command: 2,
                Walk.scratchpad: 2, Walk.focus: 3, Walk.click: 3, Walk.subspaces: 3, Walk.focus_monitor: 2, Walk.plug: 2,
                Walk.arrange: 1, Walk.unplug: 1, Walk.replug: 3, Walk.lines: 2, Walk.workspace: 2, Walk.reload: 1,
                Walk.lock: 1, Walk.record: 3}


def main():
    rng = random.Random(SEED)
    edid = Path(os.environ['TMPDIR'], 'edid')
    edid.write_text(MONITORS[0])
    pipe = Path(os.environ['TMPDIR'], 'input')
    os.mkfifo(pipe)
    done = []
    try:
        with Session(CONFIG + workspaces(FIRST_LINES), FAKE_EDID=str(edid), FAKE_INPUT=str(pipe), LD_PRELOAD=':'.join(SHIMS),
                     WLR_HEADLESS_OUTPUTS='1') as session:
            session.x11_display()
            walk = Walk(session, rng, os.open(pipe, os.O_RDWR))
            while len(done) < STEPS:
                step = rng.choices(list(STEP_WEIGHTS), STEP_WEIGHTS.values())[0]
                done.append(step.__name__)
                drawn = walk.draw_recorded()
                swipes = step is not Walk.click and walk.swipe()  # a click in a swipe is for no window
                result = step(walk)
                if swipes:
                    walk.fingers('swipe end 400')
                walk.check_recorded(drawn)
                if result is False and not swipes:
                    done.pop()
                    continue
                done[-1] = f'{step.__name__} {result}{" in a swipe" * swipes}'
                walk.check()
                if len(done) % 10 == 0:
                    walk.check_rest(done[-1])
            done.append('finish')
            walk.finish()
    except BaseException:
        print('\n'.join(f'{i}: {step}' for i, step in enumerate(done)), file=sys.stderr)
        print(f'seed {SEED}, step {len(done) - 1}. Again: make test-random SEED={SEED}', file=sys.stderr)
        raise
    print(f'seed {SEED}: {len(done)} steps')


main()
