#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Random steps on a live shale. After each step, for each window of a client that lives:
shale lists it exactly once, it has what its rule and the user gave it, the focus is on a window on a
monitor or on none, a new window is in the focused subspace, a window that somebody records goes on drawing, and a client of the event stream knows
what the queries say. At the end every window can still
get the focus. A scene in which nothing changes draws no frame, also in the overview, in a move with two keys, with
a mirror and while it is locked. Many steps run while three fingers pull another workspace in, or while a client is stopped
for longer than its neighbours wait for it.

random_session.py SEED [STEPS]; a failure prints the steps and the seed. SHALE_CHECK_MODEL makes shale
check its own model after each command, and the sanitizer build stops at the first memory error."""
import contextlib
import os
import random
import resource
import shlex
import shutil
import signal
import subprocess
import sys
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, Session  # noqa: E402
from stream import KINDS, SINGLES, Stream  # noqa: E402

SEED = int(os.environ.get('RANDOM_SEED') or sys.argv[1])
STEPS = int(sys.argv[2]) if len(sys.argv) > 2 else 150
MAX_WINDOWS = 7
# The release build has no touchpad.
SHIMS = [os.environ[name] for name in ('FAKE_EDID_SO', 'FAKE_INPUT_SO') if name in os.environ]
# A walk has empty cells or recordings: they give windows a width at which Mesa crashes (docs/known-issues.md). So would a row of
# 18 px above them.
CELLS = SEED % 2 == 0
# llvmpipe draws in blocks of 4 rows. In a recording of a window whose height is no multiple of 4, such as 1280x1, the last ones
# can pass the end of the buffer, and shale ends in Mesa (docs/known-issues.md). So no such window is recorded, nor made of one that is.
SOFTWARE = os.environ.get('WLR_RENDERER_FORCE_SOFTWARE') == '1'
# A new window takes an empty monitor of its workspace.
SPANS = SEED % 2 == 1
# The name of a window starts with its kind, and the rule goes by the name.
RULES = {
    'plain': {},
    'glass': {'opacity': 0.5, 'corner': 9, 'border': 'off'},
    'top': {'level': 'above', 'marked': True, 'corner': 3},
    'dark': {'minimized': True},
    'pad': {'state': 'scratchpad', 'level': 'below', 'border': 'off', 'opacity': 0.7},
}
# As fake_edid.so reads them. One is longer than most, over 128 bytes.
MONITORS = ['DP-1 Acme One 1', f'DP-2 {"Long" * 15} {"Name" * 15} {"2" * 30}', 'DP-3 Acme Three 3', 'DP-4 Acme Four 4']


def covers(box, x, y):
    return box['x'] <= x < box['x'] + box['width'] and box['y'] <= y < box['y'] + box['height']


def meets(box, other):
    return all(box[at] < other[at] + other[size] and other[at] < box[at] + box[size] for at, size in (('x', 'width'), ('y', 'height')))


def lua(value):
    return f'"{value}"' if isinstance(value, str) else str(value).lower()


CONFIG = '''config{["gestures.follow_fingers"] = true, ["border.fade_ms"] = 60, focused_border_color = "#5CC4C4,#C678DD,45deg",
  marked_border_color = "#FFFFFF", floating_border_color = "#E5C07B"}
''' + f'config("layout.span", {str(SPANS).lower()})\nconfig{{["tabs.enabled"] = true, ["tabs.height"] = 20}}\n' + '\n'.join('rule("%s-*", {%s})' % (kind, ', '.join(f'{k} = {lua(v)}' for k, v in rule.items()))
                   for kind, rule in RULES.items() if rule)
# The third one is smaller than the others, as a laptop beside a dock.
CONFIG += ''.join('\nmonitor("%s", {mode = "1280x720@60", scale = %s})' % (':'.join(m.split()[1:]), scale)
                  for m, scale in zip(MONITORS, (1, 1, 1.5, 1)))
# A third of the walks has rows or canvases and moves its windows: one on its way out can get the focus.
# It has no swipes: after one the focus changes only when the workspace has arrived.
MOVES = SEED % 3 == 0
if MOVES:
    CONFIG += '\nanimation("moves", {geometry = {duration_ms = 200%s}})\nconfig{["animation.profile"] = "moves", ["layout.default"] = "%s"}' % (
        # Half of them change the size on the way too, and far past the end.
        ', tracks = {"scale"}, curve = "cubic-bezier(0.1,3,0.9,3)"' if SEED % 2 else '', 'canvas' if SEED % 4 > 1 else 'columns')
    CONFIG += '\nconfig("canvas.free_placement", true)'
else:  # The others change the workspace as one picture.
    CONFIG += '\nanimation("comes", {show = {duration_ms = 150}, hide = {duration_ms = 0}})\n'
    CONFIG += 'config{["animation.profile"] = "comes", ["animation.workspace_change"] = "%s"}' % ('slide' if SEED % 3 == 1 else 'fade')
CONFIG += '''
-- The first window at the left, the others beside it. Now and then it fails.
layout("stack", function(area, windows)
    if #windows % 8 == 7 then error("seven") end
    if #windows == 1 then return {area} end
    local width, y, total, boxes = math.floor(area.width * windows[1].weight_x / (windows[1].weight_x + windows[2].weight_x)), 0, 0, {}
    boxes[1] = {x = 0, y = 0, width = width, height = area.height}
    for i = 2, #windows do total = total + windows[i].weight_y end
    for i = 2, #windows do
        local height = area.height * windows[i].weight_y / total
        boxes[i] = {x = width, y = y, width = area.width - width, height = height}
        y = y + height
    end
    return boxes
end)
command("hide", function(args)
    shale.run("node", args[1], "-g", "minimized")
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
        self.in_scratchpad = rule.get('state') == 'scratchpad'
        flags = {flag for flag in ('marked', 'minimized') if rule.get(flag)}
        self.flags = flags | ({'borderless'} if rule.get('border') == 'off' else set())
        self.level = rule.get('level', 'normal')
        self.opacity = rule.get('opacity', 1.0)
        self.corner = rule.get('corner', 0)
        self.rule = {'opacity': self.opacity, 'corner': self.corner, 'border': rule.get('border', 'on')}

    def dress(self, **options):
        """The options of a rule that count now."""
        self.opacity = options.get('opacity', self.opacity)
        self.corner = options.get('corner', self.corner)
        if 'border' in options:
            self.flags = self.flags - {'borderless'} | ({'borderless'} if options['border'] == 'off' else set())


class Walk:
    def __init__(self, session, rng, touchpad):
        self.session = session
        self.touchpad = touchpad
        self.rng = rng
        self.windows = {}
        self.opened = 0
        self.here = None  # the focused subspace, or the last one while no monitor is here
        self.plugged = [MONITORS[0]]
        self.locker = None
        self.loads = 1  # of the config
        self.recorder = None
        self.lister = session.client()
        self.recorded = []
        self.stream = session.stream
        self.route = random.Random(SEED)  # its own, so that the steps of a seed stay the same

    # --- what shale says
    def listed(self):
        return self.session.state().listed()

    def ids(self):
        return {w['app_id']: w['id'] for w in self.listed()}

    def monitors(self):
        """The ones that are on, from left to right."""
        return sorted((m for m in self.session.state().monitors.values() if m['awake']), key=lambda m: (m['box']['x'], m['box']['y']))

    def shown(self):
        """The windows that shale must list."""
        return sorted(w.name for w in self.windows.values() if not w.in_scratchpad)

    def place_twice(self, node, largest):
        """A box, and another one while the window is on its way there."""
        for size in self.route.sample(['1x1', '60x60', largest], self.route.randrange(3)):
            self.ipc('node', node, '--place', f'0,0,{size}')

    def height(self, window, height):
        """Of a box: 8 is 4 inside of the border."""
        return '8' if SOFTWARE and height == '1' and window in self.recorded else height

    def pads(self):
        """The windows in the scratchpad, with their ids."""
        return {w['app_id']: str(w['id']) for w in self.session.state().windows.values() if w['state'] == 'scratchpad'}

    def pick(self):
        """A window outside the scratchpad, and its id."""
        name = self.rng.choice(self.shown())
        return self.windows[name], self.ids()[name]

    def subspace(self):
        """Of a window by its id, which also finds the guest of another monitor, or of a monitor by its name."""
        ids = [hex(w['subspace']['id']) for w in self.listed()]
        if ids and self.rng.random() < 0.5:
            return self.rng.choice(ids)
        if self.rng.random() < 0.3:  # also one that nobody opened so far
            return self.rng.choice(self.session.state().names())
        monitor = self.monitor()
        names = monitor != 'none' and self.session.state().names(monitor) or ['none']  # it can be blank
        return f'{monitor}/{self.rng.choice(names)}'

    def monitor(self):
        """Any monitor, also one that waits for its monitor."""
        return self.rng.choice([*self.session.state().monitors.values()] or [{'name': 'none'}])['name']

    def ipc(self, *args):
        self.stream.catch_up()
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
        self.session.ipc('query', '-T')  # shale has read them

    def swipe(self):
        """Often three fingers pull another workspace in while a step runs. The release returns it, or takes it."""
        if len(SHIMS) < 2 or self.route.random() < 0.5:
            return False
        self.fingers('swipe begin 3', f'swipe update {self.route.choice((-900, -500, 100, 900))} 0 100')
        return True

    def pause(self):
        """Stops a client now and then. It goes on by itself, as the step can need it."""
        clients = [w.client.process.pid for w in self.windows.values()]
        if not clients or self.route.random() < 0.6:
            return None
        pid = self.route.choice(clients)

        def signal_client(number):
            with contextlib.suppress(ProcessLookupError):  # the step closed it
                os.kill(pid, number)
        signal_client(signal.SIGSTOP)
        timer = threading.Timer(self.route.choice((.02, .2)), signal_client, (signal.SIGCONT,))
        timer.start()
        return timer

    # --- the rules
    def draw_recorded(self):
        """Before a step. A step that hides the window must not take the answer away, also not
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
        self.session.wait(lambda: self.has() == self.want(), lambda: f'the stream to have {self.want()}, not {self.has()}')
        self.check_shown()

    def want(self):
        """What the walk knows, or another protocol: the scratchpad, the session, and the identifiers."""
        self.lister.events.clear()
        self.lister('list')
        # The layout "stack" fails with seven windows, and an error stays until the next load.
        errors = [error for error in self.stream.session['config']['errors'] if error.endswith(': seven')]
        config = {'loads': self.loads, 'errors': errors, 'error_count': len(errors)}
        return (sorted(w.name for w in self.windows.values() if w.in_scratchpad),
                {'locked': self.locker is not None, 'lock_program': 'running' if self.locker else 'none',
                 'xwayland_hangs': 0, 'idle': None, 'chain': None, 'config': config, 'keyboard': None, 'held_awake': False,
                 'stay_awake': False, 'lid_closed': False, 'tablet_mode': False, 'on_battery': False}, sorted(self.lister.events))

    def has(self):
        windows = self.session.state().windows.values()
        return (sorted(w['app_id'] for w in windows if w['state'] == 'scratchpad'), self.stream.session,
                sorted(f"listed {w['app_id']} {w['identifier']}" for w in windows if w['identifier'] or w['state'] != 'scratchpad'))

    def check_shown(self):
        """The parts of the state fit each other, and a new client gets the same as one that had each patch."""
        def late():
            stream = Stream(self.session)
            stream.apply()
            stream.close()
            state = self.session.state()
            return stream if stream.revision == state.revision else None
        late = self.session.wait(late, 'a new client')
        for key in (*KINDS, *SINGLES):
            assert getattr(late, key) == getattr(self.stream, key), f'{key}: {getattr(late, key)}, not {getattr(self.stream, key)}'
        rows = {}
        for tab in self.stream.tabs.values():
            rows.setdefault(tab['group'], []).append(tab)
        for row in rows.values():
            windows = [self.stream.windows[str(tab['id'])] for tab in row]
            assert len(row) > 1 and sorted(tab['order'] for tab in row) == [*range(len(row))], row
            assert [tab['shown'] for tab in row].count(True) == 1 and len({w['subspace'] for w in windows}) == 1, (row, windows)
        subspaces, focus = self.stream.subspaces.values(), self.stream.focus
        live = {m['id'] for m in self.stream.monitors.values() if m['in_use']}
        assert {s['monitor'] for s in subspaces} - {None} <= live, (subspaces, live)
        assert all(str(s['workspace']) in self.stream.workspaces for s in subspaces), subspaces
        shown = {(s['monitor'], s['workspace']) for s in subspaces if s['shown']}
        assert sorted(monitor for monitor, _ in shown) == sorted({s['monitor'] for s in subspaces} - {None}), f'the shown workspaces are {shown}'
        for s in subspaces:  # all parts of a workspace that are on its monitor
            assert s['shown'] == ((s['monitor'], s['workspace']) in shown), (s, shown)
        assert focus['monitor'] in live or not live and focus['monitor'] is None, f'the focus is on {focus}, not on one of {live}'
        subspace = self.stream.subspaces.get(str(focus['subspace']))
        assert not subspace or subspace['monitor'] == focus['monitor'] and subspace['shown'], (focus, subspace)
        self.here = focus['subspace'] if live else self.here
        window = self.stream.windows.get(str(focus['window']))
        if window and window['state'] == 'scratchpad':
            assert window['scratchpad_monitor'] == focus['monitor'], (focus, window)
            assert meets(window['box'], self.stream.monitors[str(focus['monitor'])]['box']), f'{window} is off its monitor'
        elif window:
            seen = self.stream.subspaces[str(window['subspace'])]
            # A sticky one stays in one part of a workspace, also when the user goes to another part, and that is empty.
            beside = 'sticky' in window['flags'] and (seen['monitor'], seen['workspace']) == (subspace['monitor'], subspace['workspace'])
            # A column of one row over several monitors can stand on another one than its subspace.
            row = SPANS and seen['workspace'] == subspace['workspace'] and window['monitor'] == focus['monitor']
            assert seen == subspace or beside or row, (focus, window)

    def check_rest(self, scene):
        """Nothing changes, so shale draws no frame: a loop would draw on in each tenth of a second."""
        end = time.monotonic() + 5
        frames = None
        while frames != (now := [(perf := self.session.query('--perf'))['frames'],
                                 [m.get('mirror_frames') for m in perf['monitors'].values()]]):
            assert time.monotonic() < end, f'shale does not stop drawing: {scene}'
            frames = now
            time.sleep(.1)

    def on_screen(self, window):
        return window['monitor'] is not None and any(m['id'] == window['monitor']['id'] for m in self.monitors())

    def check_traits(self, window, node):
        root = self.session.query('-T', '-n', node)['root']
        got = (set(root['flags']) - {'urgent'}, root['level'], root['effects']['opacity'])
        want = (window.flags, window.level, window.opacity)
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
        # A blank monitor has no subspace, and a reload can take one away.
        if not self.windows[name].in_scratchpad and str(self.here) in self.stream.subspaces:
            self.session.wait(lambda: name in self.ids(), f'{name} to open')
            at = next(w['subspace']['id'] for w in self.listed() if w['app_id'] == name)
            assert at == self.here or SPANS and self.is_alone(name, at), f'{name} is on subspace {at}, and the focus was on {self.here}'
        return name

    def is_alone(self, name, at):
        """The only tile of a monitor that shows the same workspace, or a window of the same row or canvas."""
        part, here = (self.stream.subspaces[str(id)] for id in (at, self.here))
        if part['workspace'] == here['workspace'] and part['layout'] == here['layout'] in ('columns', 'canvas'):
            return True
        tiles = [w['app_id'] for w in self.listed() if w['kind'] == 'tiled' and w['visible'] and w['monitor']['id'] == part['monitor']]
        return part['workspace'] == here['workspace'] and part['monitor'] != here['monitor'] and set(tiles) <= {name}

    def open_away(self):
        """All monitors go, and the last one shows any subspace then, often a guest. A window opens, and all come back."""
        if not self.plugged or not self.shown() or len(self.windows) == MAX_WINDOWS:
            return False
        gone = [self.unplug() for _ in self.plugged[1:]]
        self.check()
        self.focus_window(self.pick()[0])
        self.check()
        gone.append(self.unplug())
        self.check()
        name = self.open()
        self.check()
        for monitor in self.rng.sample(gone, len(gone)):
            self.plug(monitor)
            self.check()
        return name, gone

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
            ('-D', other, self.rng.choice(['east', 'north'])),
            ('-v', self.rng.choice(['west', 'east', 'north', 'south'])),
            ('-t', self.rng.choice(['tiled', 'floating', 'fullscreen', 'pseudo_tiled', 'maximized', 'maximized'])),
            ('-r', self.rng.choice(['next', 'prev', '0.4']))])
        if self.try_ipc('node', node, *command) and command[1] == 'floating':
            self.place_twice(node, '100%x100%')
        return window.name, command

    def tab(self):
        """Into the row of another window, out of it, or along it."""
        if not self.shown():
            return False
        window, node = self.pick()
        _, other = self.pick()
        command = self.rng.choice([*[('--tab', other)] * 3, ('--untab',), ('--tab-show', self.rng.choice(['next', 'prev'])),
                                   ('--tab-order', self.rng.choice(['next', 'prev', 0]))])
        if self.try_ipc('node', node, *command) and command[0] == '--tab-show' and (focus := self.stream.windows.get(str(self.stream.focus['window']))):
            self.windows[focus['app_id']].flags -= {'minimized'}
        return window.name, command

    def put(self):
        """On a canvas to any place, by pixels or as a box, and now and then its monitor goes while it is on its way."""
        if not self.shown():
            return False
        window, node = self.pick()
        far, size = (-900, -40, -3, 0, 7, 60, 1300), ('1', '200', '304', '50%', '100%')
        command = self.rng.choice([('-v', self.rng.choice(far), self.rng.choice(far)),
                                   ('--place', f'{self.rng.choice(far)},{self.rng.choice(far)},{self.rng.choice(size)}x{self.height(window, self.rng.choice(size))}')])
        done = self.try_ipc('node', node, *command)
        w = next(w for w in self.stream.windows.values() if w['id'] == node)
        cell = self.stream.tabs.get(str(node), {}).get('group')  # the tab that was in front can show a little longer
        around = [o for o in self.stream.windows.values() if o['subspace'] == w['subspace'] and o['state'] == w['state'] == 'tiled' and o['visible']
                  and not o['fullscreen'] and not o['maximized'] and o['id'] != node
                  and (cell is None or self.stream.tabs.get(str(o['id']), {}).get('group') != cell)]
        if done and w['visible'] and not w['fullscreen'] and self.stream.subspaces[str(w['subspace'])]['layout'] == 'canvas':
            assert not any(meets(w['box'], o['box']) for o in around), f'{w} lies on one of {around}'
        unplugs = self.route.choice([None, None, None, self.replug, self.unplug])
        gone = unplugs and unplugs()
        if gone and unplugs == self.unplug:
            self.plug(gone)
        return window.name, command, done, gone

    def rush(self):
        """Some windows go into one row, and the next command comes while its columns still move."""
        if len(self.shown()) < 3:
            return False
        names, subspace, said = self.rng.sample(self.shown(), min(4, len(self.shown()))), self.subspace(), []
        for name in names:
            self.try_ipc('node', self.ids()[name], '-w', subspace)
        for _ in range(10):
            name, command = self.rng.choice(names), self.rng.choice(['-f', '-f', '-f', '-t fullscreen', '-t maximized', '-t tiled', '-r 0.7', '-v east'])
            said.append((name, command))
            if command == '-f':
                self.focus_window(self.windows[name])
            else:
                self.try_ipc('node', self.ids()[name], *command.split())
        return said

    def empty_cells(self):
        """Of the focused subspace. A preselected space counts too."""
        def leaves(node):
            return [leaf for child in node['children'] for leaf in leaves(child)] if 'children' in node else [node]
        root = self.session.query('-T')['root']
        return [leaf['id'] for leaf in leaves(root) if not leaf['window']] if root else []

    def cells(self):
        """Empty cells come, and a window goes to one, or they swap, or one gets the focus."""
        if not CELLS or not self.shown():
            return False
        window, node = self.pick()
        # Four, not three: a recorded window whose width is no multiple of 4 crashes llvmpipe (docs/known-issues.md).
        commands = [('node', '-i'), ('subspace', self.subspace(), '--add-spacer', node), ('node', node, '--split', 'east', '4'),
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
        self.ipc('node', node, '-g', 'minimized')
        window.flags ^= {'minimized'}
        return window.name

    def stick(self):
        """A sticky window is on each subspace of its monitor, and also there when that monitor goes and comes back."""
        if not self.shown():
            return False
        window, node = self.pick()
        self.ipc('node', node, '-g', 'sticky=on')
        window.flags |= {'sticky'}
        for id, name in [(s['id'], s['name']) for s in self.stream.subspaces.values()]:
            # None for a workspace that nobody opened so far. It opens on a blank monitor with the focus, and the window goes along.
            monitor = next(w for w in self.listed() if w['id'] == node)['monitor']['id']
            if monitor and self.stream.subspaces[str(id)]['monitor'] == monitor and self.try_ipc('subspace', hex(id), '-f'):
                self.check()
                if self.stream.subspaces[str(id)]['monitor'] != monitor:
                    continue  # it was hidden, and opened on the blank monitor with the focus
                w = next(w for w in self.listed() if w['id'] == node)
                hidden = 'minimized' in window.flags or w['kind'] == 'fullscreen'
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
        self.windows[name].flags ^= {'minimized'}
        hidden = 'minimized' in self.windows[name].flags
        self.session.wait(lambda: ('minimized' in self.stream.windows[ids[name]]['flags']) == hidden, command)
        return name, command

    def scratchpad(self):
        """Into the scratchpad, or out of it."""
        window = self.rng.choice(list(self.windows.values())) if self.windows else None
        if window is None or self.locker or (window.in_scratchpad and not self.plugged):
            return False  # it shows only on a monitor
        if window.in_scratchpad:
            self.take_out(window)
        elif self.focus_window(window):
            self.ipc('scratchpad', 'move', window.name)
            window.in_scratchpad = True
        return window.name

    def pad(self):
        """A command takes a window of the scratchpad by its id, also while it hides."""
        pads = {} if self.locker or not self.plugged else self.pads()
        if not pads:
            return False
        name = self.rng.choice(sorted(pads))
        window, node, before = self.windows[name], pads[name], self.stream.focus['window']
        place = [self.rng.choice(['0', '-20', '50%', '100%', '900', '3000', '-5000']) for _ in 'xy']
        size = [self.rng.choice(['50%', '100%', '304', '2000', '1']) for _ in 'xy']
        size[1] = self.height(window, size[1])
        command = self.rng.choice([*[('-f',), ('--place', f'{",".join(place)},{"x".join(size)}')] * 3, ('-g', 'marked'), ('-w', self.subspace()),
                                   ('-w', self.subspace(), '-t', 'floating'), ('-m', self.monitor()), ('-c',), ('-k', '-f')])
        done = self.try_ipc('node', node, *command)
        if command[0] == '-f':
            assert done and self.has_focus(name), f'{name} does not get the focus: {self.stream.focus}'
            self.place_twice(node, '5000x5000')  # it is still on its way in
        elif command[0] == '-g':
            assert done
            window.flags ^= {'marked'}
        elif command[0] in ('-w', '-m'):
            window.in_scratchpad = name in self.pads()
            now = self.stream.focus['window']
            assert before in (None, now, int(node)), f'the focus goes from {before} to {now}'
        elif command[0] == '-c':
            self.session.wait(lambda: window.client.take(f'closed {name}'), 'the client to close')
            del self.windows[name]
        elif command[0] == '-k':
            for gone in [w.name for w in self.windows.values() if w.client is window.client]:
                del self.windows[gone]
        return name, command, done

    def dress(self):
        """An option of a rule for one window alone, or the rule again."""
        ids = {**self.ids(), **self.pads()}
        if not ids:
            return False
        name = self.rng.choice(sorted(ids))
        option, value = self.rng.choice([('opacity', 0.25), ('opacity', 1.0), ('corner', 9), ('corner', 0), ('border', 'off'), ('border', 'on')])
        window = self.windows[name]
        if self.rng.random() < 0.6:
            command, options = ('--override', f'{option}={value}'), {option: value}
        elif self.rng.random() < 0.5:
            command, options = ('--clear-override', option), {option: window.rule[option]}
        else:
            command, options = ('--clear-override',), window.rule
        if self.try_ipc('node', ids[name], *command):
            window.dress(**options)
        return name, command

    def all_windows(self):
        """All windows of a workspace hide or close."""
        name = self.rng.choice([*self.session.state().workspaces.values()])['name']
        inside = [self.windows[w['app_id']] for w in self.listed() if w['subspace']['name'] == name]
        command = self.rng.choice(['--minimize', '--minimize', '--close'])
        if not self.try_ipc('workspace', command, name):
            assert command == '--minimize' or not inside, f'{name} keeps {[w.name for w in inside]}'
            return False
        for window in inside:
            if command == '--minimize':
                window.flags |= {'minimized'}
            else:
                self.session.wait(lambda w=window: w.client.take(f'closed {w.name}'), 'the client to close')
                del self.windows[window.name]
        return name, command

    def take_out(self, window):
        # One that moved there has its own name as profile, as one that opened there.
        # One that opened just now can still be on its way, and a toggle also hides.
        if not self.has_focus(window.name):
            self.session.wait(lambda: self.try_ipc('scratchpad', 'toggle', window.name) and self.has_focus(window.name),
                              f'{window.name} in the scratchpad')
        self.ipc('scratchpad', 'move')
        window.in_scratchpad = False

    def focus(self):
        if not self.shown():
            return False
        window, _ = self.pick()
        self.focus_window(window)
        return window.name

    def check_refocus(self, window):
        """The window has the focus already, and the order of the windows is right: nothing to draw."""
        def perf():
            return self.session.query('--perf')
        for _ in range(5):  # on a busy machine a window can still draw its last change: that is not of the focus
            before = {'damage_px': None}
            while before['damage_px'] != (before := perf())['damage_px']:
                # A move takes 200 ms and can change no pixel before its end, and a change of size waits up to 150 ms
                # for its clients.
                time.sleep(.3)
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
        does not, and none does while the session is locked. Only this shows a window:
        check() sees a hidden one that shale shows on its own."""
        node = self.ids()[window.name]
        self.try_ipc('node', node, '-f')
        w = next(w for w in self.listed() if w['id'] == node)
        if self.on_screen(w) and not self.locker:
            window.flags -= {'minimized'}
            assert w['focused'], f'{window.name} does not get the focus: {w}'
        return w['focused']

    def click(self):
        """In the middle of a window, if possible one with others there. The one that is in front gets the focus."""
        if self.locker or not self.windows:
            return False
        monitors = [monitor for monitor in self.stream.monitors.values() if monitor['in_use']]
        spots = []
        for monitor in monitors:
            stack = [self.stream.windows[str(id)] for id in monitor['stack']]
            shown = [s for s in self.stream.subspaces.values() if s['monitor'] == monitor['id'] and s['shown']]
            if len(shown) > 1 and any(s['layout'] in ('columns', 'canvas') for s in shown):
                continue  # the stream does not say where a window ends that the subspace beside it cuts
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
        # The middle of the pixel: a share of the layout can round down to the window beside it.
        hand('pointer', *map(str, (2 * (x - left) + 1, 2 * (y - top) + 1, 2 * (right - left), 2 * (bottom - top))))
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
        command = self.rng.choice([(a, '-f'), (a, '-s', b), (a, '-l', self.rng.choice(['next', 'columns', 'canvas', 'stack', 'tree'])),
                                   (a, '-v', self.rng.choice([-1, -0.3, 0, 0.5]), self.rng.choice([-0.4, 0, 0.6, 2]))])
        self.try_ipc('subspace', *command)
        return command

    def focus_monitor(self):
        """Any monitor gets the focus. On a blank one there is nothing for a command."""
        name = self.monitor()
        if self.try_ipc('monitor', name, '-f') and not self.session.state().names(name):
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
        boxes = [(monitor['connector'], monitor['box']) for monitor in self.monitors()]
        if len(boxes) < 2:
            return False
        name, box = boxes[-1]
        self.session.ipc('monitor', name, '--position', f"{boxes[0][1]['x'] - box['width']},{box['y']}")
        self.check()
        for connector, box in boxes:  # all: a monitor without a set position gives way to the others
            self.session.ipc('monitor', connector, '--position', f"{box['x']},{box['y']}")
        return name

    def rescale(self):
        """The user gives a monitor another scale and takes it back, with a step in between. Rows and canvases part and join, and the
        next command moves no window of a canvas any more."""
        if not self.plugged:
            return False
        monitor, more = self.rng.choice(self.monitors()), self.rng.choice((1.25, 1.5))
        step = self.rng.choice([Walk.open, Walk.close, Walk.move, Walk.focus, Walk.focus_monitor])
        self.ipc('monitor', monitor['name'], '--scale', monitor['scale'] * more)
        self.check()
        between = step(self)
        self.check()
        self.ipc('monitor', monitor['name'], '--scale', monitor['scale'])
        self.check()

        def canvases():
            self.stream.catch_up()
            return {w['app_id']: (w['box'], w['monitor']) for w in self.stream.windows.values()
                    if w['state'] == 'tiled' and self.stream.subspaces[str(w['subspace'])]['layout'] == 'canvas'}
        before = canvases()
        if self.stream.focus['window']:
            self.ipc('node', self.stream.focus['window'], '-f')
            assert canvases() == before, f'after the scale of {monitor["name"]} a command moves {before} to {canvases()}'
        return monitor['name'], more, step.__name__, between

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
            self.ipc('node', self.pads()[pad], '-f')
            assert self.has_focus(pad), f'{pad} does not get the focus: {self.stream.focus}'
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
        there the rectangle does not count."""
        listed = self.listed()
        full = {w['monitor']['id'] for w in listed if w['kind'] == 'fullscreen' and w['monitor']}
        corners = {m['id']: m['box'] for m in self.monitors()}
        places = {}
        for w in listed:
            box, corner = dict(w['box']), corners.get(w['monitor'] and w['monitor']['id'])
            if corner:
                box['x'], box['y'] = box['x'] - corner['x'], box['y'] - corner['y']
            counts = corner and (w['kind'] in ('floating', 'fullscreen')
                                 or w['monitor']['id'] not in full)
            # One that leaves counts as visible until it is off.
            places[w['app_id']] = (w['kind'], w['subspace']['id'], w['monitor'] and w['monitor']['name'], SEED % 3 != 1 or w['visible'], counts and box)
        self.stream.catch_up()
        for m in self.monitors():
            places[m['connector']] = (self.session.state().names(m['name']), sorted(
                s['name'] for s in self.stream.subspaces.values() if s['monitor'] == m['id'] and s['shown']))
        return places

    def leaving(self):
        """The tiles that count as visible and are beside their monitor."""
        def meets(a, b):
            return all(a[at] < b[at] + b[size] and b[at] < a[at] + a[size] for at, size in (('x', 'width'), ('y', 'height')))
        return [w['app_id'] for w in self.listed() if w['visible'] and w['kind'] == 'tiled' and w['monitor']['id'] and not meets(w['box'], w['monitor']['box'])]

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
        self.session.until(lambda: all(0 <= w['box'][k] - self.session.root(w['id'])['content_size'][k] < 12 for w in self.listed()
                                       if w['kind'] == 'floating' and w['visible'] and self.windows[w['app_id']].client.program == 'WAYLAND_CLIENT_BIN'
                                       for k in ('width', 'height')), 'the floating windows to draw')
        # In columns and on a canvas a window slides out of view, and is visible until it is off. Else it can end that in between.
        self.session.wait(lambda: not self.leaving(), lambda: f'the windows out of view to be off: {self.leaving()}')
        before, order = self.places(), [m['name'] for m in self.monitors()]
        heights = {m['connector']: (m['box']['y'], m['box']['height']) for m in self.monitors()}
        tiled = [(w, self.stream.subspaces[str(w['subspace']['id'])], w['monitor'] and w['monitor']['name']) for w in self.listed() if w['kind'] in ('tiled', 'pseudo_tiled')]
        ids = {m['id']: m['connector'] for m in self.monitors()}
        shown = {(s['name'], ids[s['monitor']]) for s in self.stream.subspaces.values() if s['shown'] and s['monitor'] in ids}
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
        if SPANS:  # One row or plane goes over the monitors of the same height, from left to right.
            other_order = order != [m['name'] for m in self.monitors()]
            # A monitor that showed nothing of it takes a window that lost its monitor, and keeps it.
            left = {(subspace['name'], heights[monitor]) for w, subspace, monitor in tiled if w['visible'] and monitor and monitor not in [m.split()[0] for m in gone]}
            # One of another height was not in the row. Its subspace halves a monitor that is, and the widths are for the narrowest.
            guests = {(name, heights[monitor]) for name, monitor in shown if monitor in [m.split()[0] for m in gone]}
            # For a scratchpad window unplug() gives the focus to a monitor, and a row goes along.
            pads = any(w.in_scratchpad for w in self.windows.values())
            for w, subspace, monitor in tiled:
                guest = any(name == subspace['name'] and height != heights.get(monitor) for name, height in guests)
                if subspace['layout'] in ('columns', 'canvas') and (other_order or guest or pads or (subspace['name'], heights.get(monitor)) not in left):
                    moved.pop(w['app_id'], None)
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
        """Shows all subspaces of a workspace at once, or the one beside it."""
        name = self.rng.choice([*self.session.state().workspaces.values()])['name']
        command = self.rng.choice([('-a', name), ('-f', self.rng.choice(['next', 'prev', 'last']))])
        self.try_ipc('workspace', *command)
        return command

    def record(self):
        """A window capture, frame after frame. A lock ends it."""
        names = [name for name in self.shown() if self.windows[name].client.program == 'WAYLAND_CLIENT_BIN'
                 and self.windows[name] not in self.recorded]
        if SOFTWARE:
            ids = self.ids()
            names = [name for name in names if self.session.root(ids[name])['content_size']['height'] % 4 == 0]
        if self.locker or not names:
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

    def covered(self, name):
        """Whether the windows in front of a focused one leave nothing of it: such a window gets no frame."""
        def rank(w):
            # Each floating window is in front of all tiles. The level counts among those of its kind, and not when they are fullscreen.
            full = w['kind'] == 'fullscreen'
            return full, w['kind'] == 'floating', full or ('below', 'normal', 'above').index(w['level'])

        def edges(box):
            return box['x'], box['y'], box['x'] + box['width'], box['y'] + box['height']
        windows = {w['app_id']: w for w in self.listed() if w['visible']}
        left, top, right, bottom = edges(windows[name]['box'])
        front = [edges(w['box']) for w in windows.values() if rank(w) > rank(windows[name])]
        screens = [edges(m['box']) for m in self.monitors()]

        def within(x, y, boxes):
            return any(l <= x < r and t <= y < b for l, t, r, b in boxes)
        xs = {left, *(x for box in front + screens for x in box[::2] if left < x < right)}
        ys = {top, *(y for box in front + screens for y in box[1::2] if top < y < bottom)}
        return all(within(x, y, front) for x in xs for y in ys if within(x, y, screens))

    def finish(self):
        """Every window is still there for the user: with a monitor, shown, it gets the focus."""
        if self.locker:
            self.lock()
        while self.plug():
            pass
        self.check()
        for window in list(self.windows.values()):
            if window.in_scratchpad:
                self.take_out(window)
            assert self.focus_window(window), f'{window.name} is lost'
            self.check()
            if window.client.program == 'WAYLAND_CLIENT_BIN' and not self.covered(window.name):  # no commit of it waits any more
                window.client('draw', window.name)
                self.session.wait(lambda w=window: w.client.take(f'frame {w.name}'), f'a frame of {window.name}')
            self.check_refocus(window)
        self.check_rest('a subspace')
        source, mirror, *_ = (m['name'] for m in self.monitors())  # a release build has names of its own
        for scene, begin, end in (('the overview', ('overview', 'open'), ('overview', 'close')),
                                  ('a mirror', ('monitor', mirror, '--mirror', source),
                                   ('monitor', mirror, '--mirror', 'off'))):
            self.session.ipc(*begin)
            self.check_rest(scene)
            self.session.ipc(*end)
        if self.shown() and self.try_ipc('node', 'focused', '--pick-place'):
            self.check_rest('the move with two keys')
        self.lock()  # ends the move
        self.check_rest('a lock')
        self.lock()


STEP_WEIGHTS = {Walk.open: 6, Walk.open_away: 2, Walk.close: 2, Walk.kill: 1, Walk.move: 8, Walk.cells: 5, Walk.tab: 6, Walk.hide: 2, Walk.stick: 2, Walk.command: 2,
                Walk.scratchpad: 2, Walk.pad: 4, Walk.dress: 2, Walk.all_windows: 1, Walk.focus: 3, Walk.click: 3, Walk.subspaces: 3, Walk.focus_monitor: 2, Walk.plug: 2,
                Walk.arrange: 1, Walk.unplug: 1, Walk.replug: 3, Walk.lines: 2, Walk.workspace: 2, Walk.reload: 1,
                Walk.lock: 1, Walk.record: 3, **({Walk.rush: 6, Walk.put: 6} if MOVES else {}), **({Walk.rescale: 4} if MOVES and SPANS else {})}


def print_crash(server):
    """Where shale crashed. The core stays where the system keeps it, or in the folder of the run."""
    gdb = ['-batch', '-ex', 'set print frame-arguments none', '-ex', 'bt']
    command = ['coredumpctl', 'debug', str(server.pid), '--debugger-arguments=' + shlex.join(gdb)]
    if not Path('/proc/sys/kernel/core_pattern').read_text().startswith('|'):
        core = max(Path.cwd().glob('core*'), key=lambda path: path.stat().st_mtime, default='none')
        print(f'the core of shale: {core}', file=sys.stderr)
        command = ['gdb', *gdb, os.environ['SHALE_BIN'], str(core)]
    if shutil.which(command[0]):
        said = subprocess.run(command, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=60).stdout
        print('\n'.join(line for line in said.splitlines() if line.startswith('#')), file=sys.stderr)


def main():
    rng = random.Random(SEED)
    edid = Path(os.environ['TMPDIR'], 'edid')
    edid.write_text(MONITORS[0])
    pipe = Path(os.environ['TMPDIR'], 'input')
    os.mkfifo(pipe)
    done = []
    session = Session(CONFIG + workspaces(FIRST_LINES), FAKE_EDID=str(edid), FAKE_INPUT=str(pipe), LD_PRELOAD=':'.join(SHIMS),
                      WLR_HEADLESS_OUTPUTS='1')
    try:
        with session:
            if 'CI' not in os.environ:  # a core has the environment
                most = resource.getrlimit(resource.RLIMIT_CORE)[1]
                resource.prlimit(session.server.pid, resource.RLIMIT_CORE, (most, most))
            session.x11_display()
            walk = Walk(session, rng, os.open(pipe, os.O_RDWR))
            while len(done) < STEPS:
                step = rng.choices(list(STEP_WEIGHTS), STEP_WEIGHTS.values())[0]
                done.append(step.__name__)
                drawn = walk.draw_recorded()
                swipes = not MOVES and step is not Walk.click and walk.swipe()  # a click in a swipe is for no window
                done[-1] += ' in a swipe' * swipes  # for the report of a step that fails
                pause = walk.pause()
                result = step(walk)
                if pause:
                    pause.join()
                if swipes:
                    walk.fingers('swipe end 400')
                    time.sleep(.3)  # the workspace settles in at most 250 ms, at the end without a frame to wait for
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
        if session.server.returncode not in (0, -signal.SIGKILL) and 'CI' not in os.environ:
            print_crash(session.server)
        print(f'seed {SEED}, step {len(done) - 1}. Again: make test-random SEED={SEED}', file=sys.stderr)
        raise
    print(f'seed {SEED}: {len(done)} steps')


main()
