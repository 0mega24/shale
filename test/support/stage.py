# SPDX-License-Identifier: BSD-2-Clause
"""A session with two monitors and a hand: it moves the devices, and the clients say what reaches them."""
import os
import signal
import subprocess
import time
from pathlib import Path

from session import HANG, Session, own_processes

LEFT, RIGHT, MIDDLE = 272, 273, 274
SHIMS = ('FAKE_INPUT_SO', 'FAKE_EDID_SO', 'FAIL_COMMIT_SO')
FAKES = not os.environ['BUNDLED']  # the release build takes no shim, so it has no touch panel and no pen


class Stage(Session):
    border = 0

    def __init__(self, config='', args=(), **env):
        super().__init__(f'config{{border_width = {self.border}, outer_gap = 0, ["overview.animation"] = "none"}}\n' + config, args,
                         **({'LD_PRELOAD': ':'.join(os.environ[name] for name in SHIMS)} if FAKES else {}) | {'WLR_HEADLESS_OUTPUTS': '2'} | env)
        self.env['FAKE_INPUT'] = str(self.path/'input')
        os.mkfifo(self.env['FAKE_INPUT'])
        self.pipe = os.open(self.env['FAKE_INPUT'], os.O_RDWR)
        self.env['FAIL_COMMIT'] = str(self.path/'refused')
        self.refuse()
        self.named = {}
        self.env['BOUND'] = str(self.path/'bound')  # what a binding of the test writes to
        os.mkfifo(self.env['BOUND'])
        self.bound = []
        file = open(os.open(self.env['BOUND'], os.O_RDWR | os.O_NONBLOCK), 'rb', buffering=0)
        self.watch(file, lambda: self.bound.extend(file.read().splitlines()))

    def __enter__(self):
        super().__enter__()
        self.hand = self.client()
        self.hand('modifiers', '0')  # a seat has a keyboard and a pointer once there is a device
        self.hand('pointer-by', '0', '0')
        self.measure()
        return self

    def __exit__(self, *error):
        os.close(self.pipe)
        return super().__exit__(*error)

    # --- the clients: one for each window that the test asks about
    def start(self, name, *listen, program='WAYLAND_CLIENT_BIN'):
        client = self.named[name] = self.client(program)
        devices = [device for device in listen if FAKES or device not in ('touch', 'pen')]
        if devices or program == 'X11_TEST_CLIENT_BIN':
            client('listen', *devices)
        return client

    def open(self, name, *listen, program='WAYLAND_CLIENT_BIN', fixed=False):
        client = self.start(name, *listen, program=program)
        client('open', name, *(['fixed'] if fixed else []))
        self.wait(lambda: name in self.windows(), f'the window {name}')
        return client

    def x11(self, name):
        self.x11_display()
        self.open(name, program='X11_TEST_CLIENT_BIN')

    def windows(self):
        return {w['app_id']: w for w in self.state().listed()}

    def node(self, name, *args):
        return self.ipc('node', self.windows()[name]['id'], *args)

    # --- the devices; a place is in the layout
    def measure(self):
        """After a change of the monitors."""
        boxes = [m['box'] for m in self.state().monitors.values() if m['awake']]
        self.left = min(box['x'] for box in boxes)
        self.width = max(box['x'] + box['width'] for box in boxes) - self.left
        self.top = min(box['y'] for box in boxes)
        self.height = max(box['y'] + box['height'] for box in boxes) - self.top

    def at(self, name, x=10, y=10):
        """The place of a point in a window."""
        box = self.windows()[name]['box']
        return box['x'] + x, box['y'] + y

    def move(self, x, y):
        self.hand('pointer', str(int(x) - self.left), str(int(y) - self.top), str(self.width), str(self.height))

    def press(self, button=LEFT):
        self.hand('button', str(button), '1')

    def release(self, button=LEFT):
        self.hand('button', str(button), '0')

    def key(self, code):
        self.hand('key', str(code), '1')
        self.hand('key', str(code), '0')

    def fake(self, *words):
        """To fake_input.so. shale reads the line before it answers."""
        os.write(self.pipe, (' '.join(map(str, words)) + '\n').encode())
        self.ipc('query', '-T')

    def refuse(self, monitor=''):
        """No frame reaches this monitor, or every monitor works again (fail_commit.so)."""
        Path(self.env['FAIL_COMMIT']).write_text(monitor)

    def monitors(self, name, count):
        """SIGHUP takes the last monitor away, SIGUSR2 brings one."""
        self.signal(getattr(signal, name))
        self.until(lambda: sum(m['in_use'] for m in self.state().monitors.values()) +
                   sum('mirror_of' in m for m in self.query('--perf')['monitors'].values()) == int(count), f'{count} monitors')

    def x(self, what):
        """The X server does nothing from 'stop' to 'go'."""
        server, = [pid for pid, name in own_processes().items() if name == 'Xwayland']
        os.kill(server, signal.SIGSTOP if what == 'stop' else signal.SIGCONT)

    def x_id(self, client, window):
        """For xprop and xdotool."""
        self.named[client]('id', window)
        event = next(event for event in self.named[client].events if event.startswith(f'id {window} '))
        self.named[client].events.remove(event)
        return event.split()[2]

    def property(self, client, window, name):
        return subprocess.check_output(['xprop', '-id', self.x_id(client, window), name], env=self.env, text=True, timeout=HANG)

    # --- what the clients say
    def settle(self):
        """What shale did so far has arrived, and what a client did then too."""
        for _ in range(2):
            for client in [self.hand, *self.named.values()]:
                if client.process.poll() is None:
                    client('sync')

    def news(self):
        """The events of each client since the last expect, without its own name."""
        return {name: '; '.join(' '.join(word for i, word in enumerate(event.split()) if i != 1 or word != name)
                                for event in client.events)
                for name, client in self.named.items() if client.events}

    def expect(self, what, **want):
        """Each client got these events and no others. Some come with a later frame."""
        want = {name: events for name, events in want.items() if events}

        def arrived():
            self.settle()
            got = self.news()
            wrong = [name for name in got if not f'{want.get(name, "")}; '.startswith(got[name] + '; ')]
            assert not wrong, f'{what}:\n  got  {got}\n  want {want}'
            return got == want
        self.wait(arrived, lambda: f'{what}:\n  got  {self.news()}\n  want {want}')
        for client in self.named.values():
            client.events.clear()

    def rest(self):
        """Each window has drawn at the size of its box; the client draws a width in steps of 8."""
        def drawn(w):
            edges = 0 if w['kind'] == 'fullscreen' or 'borderless' in w['flags'] else 2 * self.border
            width, height = (w['box'][k] - edges for k in ('width', 'height'))
            return self.root(w['id'])['content_size'] == {'width': width & ~7, 'height': height}
        self.until(lambda: all(drawn(w) for w in self.windows().values() if w['visible']), lambda: 'the size of ' + str(
            {name: (w['box'], self.root(w['id'])['content_size']) for name, w in self.windows().items() if not drawn(w)}))

    def forget(self):
        self.settle()
        for client in self.named.values():
            client.events.clear()

    def look(self, monitor, *area):
        """The color of a part of the monitor, or 'mixed'."""
        self.hand('look', monitor, *map(str, area))
        start = f'look {monitor} '
        line = self.wait(lambda: next((e for e in self.hand.events if e.startswith(start)), None),
                         lambda: f'{start}{area}, after {self.hand.events}')
        self.hand.events.remove(line)
        return line.removeprefix(start)

    def still(self):
        """No monitor draws any more."""
        before, end = None, time.monotonic() + HANG
        while before != (before := self.query('--perf')['monitors']):
            assert time.monotonic() < end, f'a monitor draws for {HANG} s'
            time.sleep(.2)

    def in_buffer(self, monitor, x, y, w, h):
        """An area of the layout in the memory of the monitor."""
        found = next(m for m in self.state().monitors.values() if m['connector'] == monitor)
        box, scale = found['box'], found['scale']
        x, y, w, h = ((round(n * scale)) for n in (x - box['x'], y - box['y'], w, h))
        width, height = round(box['width'] * scale), round(box['height'] * scale)
        return {'normal': (x, y, w, h), '90': (y, width - x - w, h, w), '180': (width - x - w, height - y - h, w, h),
                '270': (height - y - h, x, h, w), 'flipped-90': (y, x, h, w)}[found['transform']]

    def tap(self, x, y, monitor='HEADLESS-1'):
        """A finger on a pixel of the glass, given in the layout as if nothing was larger."""
        found = next(m for m in self.state().monitors.values() if m['connector'] == monitor)
        width, height = (round(found['box'][k] * found['scale']) for k in ('width', 'height'))
        if found['transform'].endswith(('90', '270')):
            width, height = height, width
        px, py, *_ = self.in_buffer(monitor, x, y, 0, 0)
        self.fake('panel', monitor)
        self.fake('touch down', 1, (px + (.5 if px < width else -.5)) / width, (py + (.5 if py < height else -.5)) / height)
        self.fake('touch up', 1)

    def reached(self, name):
        """Where the last finger reached the window, or None."""
        self.settle()
        downs = [event.split() for event in self.named[name].events if event.startswith('down')]
        self.forget()
        return (float(downs[-1][-2]), float(downs[-1][-1])) if downs else None

    def watch_glass(self):
        """Before the start, for shown()."""
        if FAKES:
            self.env['LD_PRELOAD'] += ':' + os.environ['MONITOR_MEMORY_SO']
            self.env['MONITOR_MEMORY'] = str(self.path)

    def shown(self, monitor, x, y, w, h):
        """The color on the monitor itself. The first frame of a new monitor makes the file: before that there is no answer."""
        self.until((self.path/monitor).exists, f'the first frame of {monitor}')
        path, *numbers = (self.path/monitor).read_text().split()
        offset, stride, _, _ = map(int, numbers)
        try:
            with open(path, 'rb') as memory:
                rows = [os.pread(memory.fileno(), w * 4, offset + row * stride + x * 4) for row in range(y, y + h)]
        except OSError:
            return 'gone'
        colors = {row[i:i + 3][::-1].hex() for row in rows for i in range(0, w * 4, 4)}
        return colors.pop() if len(colors) == 1 else 'mixed'

    def focused(self):
        return next((name for name, w in self.windows().items() if w['focused']), None)

    def do(self, steps):
        """'to a 5 5; press; a: draw a; node a -s b; ipc overview open': a method of the stage, or a command for
        the client before the colon."""
        for step in filter(None, os.path.expandvars(steps).split('; ')):
            word, *args = step.split()
            if word.endswith(':'):
                client = self.named[word[:-1]]
                client('sync')  # it has the events of the steps before
                client(*args)
                if args[0] == 'open':
                    self.wait(lambda name=args[1]: name in self.windows(), f'the window {args[1]}')
            elif word == 'node':
                ids = {name: w['id'] for name, w in self.windows().items()}
                self.ipc('node', *(ids.get(arg, arg) for arg in args))
            else:
                getattr(self, word)(*args)

    def menu(self, client, name, *kind):
        """A menu of an X11 client: no list of shale has it."""
        self.named[client]('open', name, *(kind or ['menu']))
        self.wait(lambda: self.named[client].take(f'mapped {name}'), f'the menu {name}')

    def box(self, name, *want):
        self.until(lambda: list(self.windows()[name]['box'].values()) == [*map(int, want)],
                   lambda: f'{name} at {want}, not {self.windows()[name]["box"]}')

    def is_(self, name, key, want):
        self.until(lambda: str(self.windows()[name][key]) == want, lambda: f'{name} to be {key} {want}: {self.windows()[name]}')

    def flags(self, name, *want):
        got = self.windows()[name]['flags']
        assert got == list(want), f'{name} has the flags {got}, not {want}'

    def heard(self, name, *event):
        """Waits for an event of a client."""
        self.wait(lambda: ' '.join(event) in self.named[name].events, lambda: f'{event} of {name}, which got {self.named[name].events}')

    def pointed(self, name, *place):
        """Waits until this is the last place of the pointer that the client got. While its window grows it can get others before."""
        self.wait(lambda: [event.split()[-2:] for event in self.named[name].events if event.startswith(('enter', 'motion'))][-1:] == [list(place)],
                  lambda: f'{place} of {name}, which got {self.named[name].events}')

    def where(self, name, window=None):
        """The place of its window, or of another window of this client, as an event of it."""
        x, y = self.at(window or name, 0, 0)
        self.named[name]('sync')
        self.named[name].events.append(f'at {x} {y}')

    def to(self, name, x, y):
        self.move(*self.at(name, int(x), int(y)))

    def pointer_by(self, dx, dy):
        self.hand('pointer-by', dx, dy)

    def finger(self, what, finger, *place):
        """down, motion, up or cancel; the place is a window and a point in it."""
        if place:
            x, y = self.at(place[0], int(place[1]), int(place[2]))
            monitor = next(m for m in self.state().monitors.values() if m['awake'] and
                          0 <= x - m['box']['x'] < m['box']['width'])
            box = monitor['box']
            self.fake('panel', monitor['connector'])
            place = (x - box['x']) / box['width'], (y - box['y']) / box['height']
        self.fake('touch', what, finger, *place)

    def stylus(self, what, name, x, y):
        """in, out, down, up or move."""
        x, y = self.at(name, int(x), int(y))
        self.fake('pen', what, x / self.width, y / self.height)
