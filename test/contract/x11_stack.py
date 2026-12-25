#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The X server has the windows in the order that the monitor shows, so a click goes to the window that
is seen, also when X is late or hangs.

Each X11 window has its own color. After each step of a random walk the colors of a picture are compared with the
top X window at the same points.

To count clicks that go to the wrong window, before and after a change: the part swaps with SHALE_STACK_SWAPS=900
runs so many, SHALE_STACK_STOP=0.03 stops X in each of them until just after the click (22 ms and up to 0.03 s more).
"""
import os
import random
import re
import signal
import sys
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, own_processes  # noqa: E402
from stage import FAKES, Stage  # noqa: E402

SEED, STEPS = int(os.environ.get('SHALE_STACK_SEED', '19')), int(os.environ.get('SHALE_STACK_STEPS', '80'))
SWAPS, STOP = int(os.environ.get('SHALE_STACK_SWAPS', '200')), float(os.environ.get('SHALE_STACK_STOP', '0'))
BORDER = 2
HOLD = 2  # seconds: a press waits so long for X (HOLD_LIMIT_MS)
TILE = '640 0 640 720'
# x is the X11 client and w the Wayland one. `gets` waits for the presses: the window, the place in it and the modifiers.
ROWS = [
    # A click while the last subspace fades out is for the window of the new one, also when X still has the old
    # order. When X answers too late, the click goes out all the same. X then has it and the new order on two
    # sockets, and nothing says which one it reads first: both windows are right.
    ('fades', 'x: open P; ipc subspace -f two; x: open Q; place Q 200 200 300 200; move 300 300; ipc config animation.profile stands; '
     'ipc subspace -f one; pause .1; click; gets P 298 298; ipc subspace -f two; pause .1; click; gets Q 98 98; '
     'late .3; ipc subspace -f one; click; gets P 298 298; late .3; ipc subspace -f two; click; gets Q 98 98; '
     'x stop; count; ipc subspace -f one; click; goes_out; x go; gets P|Q'),
    ('a float slides under the pointer, and the one that was there goes', 'x: open P; x: open Q; place P 200 200 300 200; '
     'place Q 800 200 300 200; move 300 300; pause .3; late .3; node Q -v -600 0; node P -w two; pause .6; click; gets Q 98 98'),
    ('one that opened on a hidden subspace has not drawn yet', 'ipc rule -a P workspace=two; x: open P; late .3; ipc subspace -f two; '
     'move 900 300; click; gets P 898 298'),
    ('a Wayland window below a float that closes', 'w: open W; x: open P; place P 200 200 300 200; move 300 300; '
     'heard w leave W; pause .3; x: close P; gone P; click; gets W'),
    # A click with ctrl waits for X with its keys, in their order. The pointer waits for nobody: a Wayland window gets its click.
    # `x stop` comes after a swap, which gives P the focus, and a click in P: that arrives when shale has read all that X sent
    # before. Else shale can stand until X goes on (docs/known-issues.md).
    ('X hangs after a swap', 'w: open W; x: open P; x: open Q; late .3; node P -s Q; hand: key 29 1; hand: modifiers 4; to P 50 50; '
     'click; hand: key 29 0; hand: modifiers 0; gets P 48 48 4; '
     'x stop; node P -s Q; to P 50 50; click; to W 50 50; click; soon W'),
    # What comes after a press that waits also waits, in its order, and goes out at once when the pointer or the keyboard leaves.
    # Xwayland then reads the press and the leave together, and gives the press to no window.
    ('a drag and a key in a press that waits', 'x: open P; x: open Q; late .3; node P -s Q; to P 50 50; press; to P 60 70; release; key 30; '
     'heard x press P 48 48; heard x release P 58 68; heard x key P 30 1; heard x key P 30 0'),
    *([('a wheel in a press that waits, both ways', 'fake mouse plug; x: open P; x: open Q; late .3; node P -s Q; to P 50 50; press; fake mouse scroll 15 120; '
        'fake mouse hscroll 15 120; fake mouse scroll -15 -120; release; in_order press P 48 48, wheel P 5, wheel P 7, wheel P 4, release P 48 48; fake mouse unplug')] if FAKES else []),
    ('the pointer leaves with a press that waits', 'x: open P; place P 200 200 300 200; pause .3; x stop; count; node P -v 10 0; to P 50 50; click; move 1200 700; '
     'is_out; x go'),
    ('the keyboard leaves with a press that waits', 'x: open P; place P 200 200 300 200; pause .3; x stop; count; node P -v 10 0; to P 50 50; click; ipc subspace -f two; '
     'is_out; x go'),
    ('a lock with a press that waits', 'w: open W; x: open P; place P 200 200 300 200; pause .3; x stop; node P -v 10 0; to P 50 50; click; w: lock; key 30; x go; '
     'pause .3; w: unlock; silent'),
    ('more motions than shale keeps', 'x: open P; place P 200 200 300 200; pause .3; x stop; count; node P -v 10 0; to P 50 50; press; flood 2100; is_out; x go; '
     'release; heard x press P 48 48'),
    # late_open shows shale nothing of the window before its map request is there too.
    ('over a fullscreen window', 'x: open P; node P -t fullscreen; x: open Q; focus P; x: open R fullscreen; focus R; '
     'late_open S fullscreen; focus S'),
    # It asks for maximize and stays tiled, before and after its map. A floating one gets it, until the user sets a state.
    ('it maximizes itself', f'x: open P; x: open Q maximized; box Q {TILE}; maximized no; x: maximize Q; maximized no; box Q {TILE}; '
     f'node Q -t floating; x: maximize Q; maximized yes; box Q 0 0 1280 720; node Q -t tiled; maximized no; box Q {TILE}'),
    ('it moves and resizes itself while a button is down, and only as a float', 'x: open P; place P 200 200 300 200; pause .3; to P 50 50; press; heard x press P 48 48; '
     'x: drag P 8; pause .3; pointer_by 40 30; release; box P 240 230 300 200; pointer_by 40 30; x: drag P 8; pause .3; pointer_by 40 30; box P 240 230 300 200; '
     'to P 50 50; press; pause .3; x: drag P 4; pause .3; pointer_by 20 10; release; box P 240 230 320 210; '
     'node P -t tiled; pause .3; box P 0 0 1280 720; to P 50 50; press; pause .3; x: drag P 8; pause .3; pointer_by 40 30; release; box P 0 0 1280 720'),
    ('it minimizes itself, and not under a lock', 'x: open P; focus P; x: minimize P; focus None; node P -g minimized=off; node P -f; focus P; w: lock; heard w locked; '
     'x: minimize P; pause .3; w: unlock; focus P'),
    ('it opens with a call for attention', 'x: open P; ipc rule -a Q workspace=two; x: open Q urgent; pause .3; flags Q urgent'),
    ('a menu keeps the keyboard, and gives it back', 'x: open P; x: open Q; node P -f; ipc rule -a M x11_popup_focus=on; menu x M; focus None; '
     'node Q -g minimized=on; pause .2; focus None; x: close M; focus P'),
    # The launcher must not give the keyboard back to a menu that closed: the sanitizer build finds the read.
    ('a menu closes while a launcher has the keyboard', 'ipc rule -a M x11_popup_focus=on; menu x M; pause .3; w: layer L top 32 exclusive; x: close M; '
     'pause .3; w: close L'),
    ('it asks for a box in the scratchpad, and keeps its own', 'x: open P; focus P; ipc scratchpad move pad; ipc scratchpad toggle pad; '
     'x: box P 10 20 300 200; pause .3; move 700 400; click; gets P 378 218; x: close P'),
    ('X dies with a click that waits', 'w: open W; x: open P; x: open Q; node P -s Q; to P 50 50; click; gets P 48 48; x stop; '
     'node P -s Q; to P 50 50; click; kill_x; gone P; gone Q; to W 50 50; click; gets W'),
]
CONFIG = '''config{["corner.radius"] = 0}
workspace("one", {"any"}) workspace("two", {"any"})
animation("stands", {hide = {duration_ms = 600000}, show = {duration_ms = 0}})
'''


class Order(Stage):
    border = BORDER

    def __enter__(self):
        super().__enter__()
        self.x11_display()
        self.named['hand'] = self.hand
        self.start('w', 'pointer')
        self.start('x', program='X11_TEST_CLIENT_BIN')
        self.server_x, = [pid for pid, name in own_processes().items() if name == 'Xwayland']
        return self

    def x(self, what):
        """Once found: a stop right after a click can find X between two moves."""
        self.stopped = time.monotonic()
        os.kill(self.server_x, signal.SIGSTOP if what == 'stop' else signal.SIGCONT)

    def late(self, seconds):
        """X does nothing for this time. The timer ends it, also when shale waits for X and does not answer here."""
        self.x('stop')
        threading.Timer(float(seconds), self.x, ('go',)).start()

    def kill_x(self):
        os.kill(self.server_x, signal.SIGKILL)

    def pause(self, seconds):
        """For what no event tells: X has the new order, or nothing more comes."""
        time.sleep(float(seconds))

    def click(self):
        self.press()
        self.release()

    def presses(self):
        self.poll()
        return [event.removeprefix('press ') for name in 'xw' for event in self.named[name].events if event.startswith('press ')]

    def gets(self, *want):
        """The press, and no other one. No sync here: X can stand."""
        want = ' '.join(want)
        got = self.wait(self.presses, 'a press')
        assert got == [want] or '|' in want and got[0].split()[0] in want, f'the click goes to {got}, not to {want}'
        for name in 'xw':
            self.named[name].events.clear()

    def in_order(self, *want):
        """What the pointer did in the X11 windows."""
        want = ' '.join(want).split(', ')

        def got():
            return [event for event in self.named['x'].events if event.split()[0] in ('press', 'release', 'wheel')]
        self.wait(lambda: len(got()) >= len(want), lambda: f'{want}, not {got()}')
        assert got() == want, f'{got()}, not {want}'

    def soon(self, *want):
        """The press did not wait behind one that X holds up: that would last HOLD, from a moment after the stop."""
        self.gets(*want)
        took = time.monotonic() - self.stopped
        assert took < HOLD, f'the click takes {took:.1f} s, as long as shale waits for X'

    def sent(self):
        """The buttons that shale has sent, as libwayland logs them."""
        return len(re.findall(r'-> wl_pointer#\d+\.button\(', self.log.read_text(errors='replace')))

    def count(self):
        self.before = self.sent()

    def goes_out(self):
        end = time.monotonic() + 5 * HOLD
        while self.sent() == self.before:
            assert time.monotonic() < end, f'the click does not go out {HOLD} s after it, while X stands'
            time.sleep(.02)

    def is_out(self):
        """No limit in time: with the sanitizers the steps alone can take longer than HOLD."""
        assert self.sent() != self.before, 'the click still waits for X'

    def silent(self):
        """The X11 client got no press and no key."""
        self.settle()
        got = [event for event in self.named['x'].events if event.split()[0] in ('press', 'release', 'key')]
        assert not got, f'{got} came'

    def flood(self, count):
        """So many motions, as from a mouse with 8000 in a second."""
        x, y = map(int, self.at('P', 60, 60))
        line = f'pointer {x - self.left} {y} {self.width} {self.height}\n'.encode()
        self.hand.process.stdin.write(line * int(count))
        self.hand.process.stdin.flush()
        self.wait(lambda: self.hand.events.count('ok') >= int(count), 'the motions')
        self.hand.events = [event for event in self.hand.events if event != 'ok']

    def place(self, name, x, y, width, height):
        """Makes the window a float with this box."""
        self.node(name, '-t', 'floating')
        box = self.windows()[name]['box']
        self.node(name, '-v', int(x) - box['x'], int(y) - box['y'])
        self.node(name, '-z', 'right', int(width) - box['width'], 0)
        self.node(name, '-z', 'bottom', 0, int(height) - box['height'])

    def late_open(self, name, *kind):
        os.kill(self.server.pid, signal.SIGSTOP)
        try:
            self.named['x']('open', name, *kind)
        finally:
            os.kill(self.server.pid, signal.SIGCONT)
        self.wait(lambda: name in self.windows(), name)

    def gone(self, name):
        self.wait(lambda: name not in self.windows(), f'the end of {name}')

    def focus(self, name):
        self.wait(lambda: str(self.focused()) == name, lambda: f'the focus on {name}, not on {self.focused()}')

    def maximized(self, want):
        def got():
            return 'yes' if 'MAXIMIZED' in self.property('x', 'Q', '_NET_WM_STATE') else 'no'
        self.until(lambda: got() == want, lambda: f'maximized: {want}')

    def reset(self):
        """No window is left, and all is as at the start."""
        self.x('go')
        for name in 'xw':
            for window in [w for w in self.windows() if (w == 'W') == (name == 'w')]:
                self.named[name]('close', window)
        self.wait(lambda: not self.windows(), 'the end of the windows')
        self.do('ipc config animation.profile none; ipc rule -r all; ipc subspace -f one; forget')


def cases(stage):
    wrong = []
    for what, steps in ROWS:
        try:
            stage.do(steps)
        except AssertionError as error:
            wrong.append(f'{what}: {error}')
        except Exception as error:  # shale stands or is gone
            error.add_note(f'in the row: {what}')
            raise
        if 'dies' not in what:
            stage.reset()
    assert not wrong, '\n'.join(wrong)


def swaps(stage):
    """Two tiles of one size change places under a still pointer: each click goes to the one that is there,
    in the last rounds before the X server has moved them."""
    stage.do('x: open P; x: open Q; move 300 300')
    wrong = []
    for i in range(SWAPS):
        if i >= SWAPS - 5:
            stage.late(.3)
        elif STOP:
            stage.late(.022 + random.random() * STOP)
        stage.do('node P -s Q; pause .02')
        name = next(n for n, w in stage.windows().items() if w['box']['x'] == 0)
        stage.click()
        got = stage.wait(stage.presses, 'a press')
        if [press.split()[0] for press in got] != [name]:
            wrong.append(f'swap {i}: the click at 300,300 goes to {got}, not to {name}: {stage.windows()}')
        stage.named['x'].events.clear()
    assert not wrong, '\n'.join([*wrong, f'{len(wrong)} of {SWAPS} clicks went to the wrong window'])


def differences(stage, colors):
    """The points where the window on the monitor is not the top X window."""
    client = stage.named['x']
    client('stack')
    stack = [event.split()[1:] for event in client.events if event.startswith('stack ')]
    client.events.clear()
    width, _, pixels = stage.capture()
    wrong = []
    for x in range(15, 1280, 30):
        for y in range(15, 720, 30):
            at = (y * width + x) * 3
            seen = colors.get(pixels[at:at + 3])
            top = [name for name, *box in stack for left, top, w, h in [map(int, box)] if left <= x < left + w and top <= y < top + h]
            if seen and top[-1:] != [seen]:
                wrong.append((x, y, seen, top[-1:]))
    return wrong


def walk(stage):
    """X and the monitor have the windows in the same order after each step."""
    colors, rng, wrong = {}, random.Random(SEED), []

    def spawn(name):
        color = f'{40 * len(colors) + 40:02x}c85a'
        colors[bytes.fromhex(color)] = name
        stage.do(f'x: open {name}; x: color {name} {color}')

    def step():
        name = rng.choice([*colors.values()])
        # minimized=off also shows a window of a hidden subspace, with an old buffer: not for this test.
        shown = stage.windows()[name]['subspace']['name'] == stage.state().focused('subspace')
        return rng.choice((
            f'node {name} -f', f'node {name} -f',
            f'node {name} -v {rng.randrange(-200, 200)} {rng.randrange(-150, 150)}',
            f'node {name} -z {rng.choice(("left", "right"))} {rng.randrange(-90, 90)} 0',
            f'node {name} -l {rng.choice(("below", "normal", "above"))}',
            f'node {name} -t {rng.choice(("floating", "floating", "tiled", "fullscreen"))}',
            f'node {name} -g minimized' if shown else f'node {name} -f',
            f'node {name} -w {rng.choice(("one", "two"))}',
            f'ipc subspace -f {rng.choice(("one", "one", "two"))}'))

    def check(what):
        end = time.monotonic() + 2
        while found := differences(stage, colors):
            if time.monotonic() > end and (found := differences(stage, colors)):  # one look can take that time
                wrong.append(f'{what}: {len(found)} points differ, x, y, on the monitor, in X: {found[:3]}')
                return
    for name in 'TNDA':
        spawn(name)
    stage.do('place D 540 400 200 150; place A 540 100 200 150; node D -v 20 0; node T -z right -30 0; node A -f; move 570 170; pause .1; click; gets A 28 68')
    check('a float over two tiles')
    # C covers B and the window above, B does not touch that window.
    for name in 'BC':
        spawn(name)
    stage.do('place B 100 300 200 200; place C 200 300 300 200; node A -l above; place A 450 300 200 150; node B -f; node C -f; '
             'move 250 400; pause .1; click; gets C 48 98')
    check('a float under a window above')
    for i in range(STEPS):
        command = step()
        try:
            stage.do(command)
        except Failed:  # the walk also tries some that the state does not allow
            pass
        check(f'step {i}: {command}')
    assert not wrong, '\n'.join([*wrong, f'seed {SEED}: {len(wrong)} of {STEPS + 2} steps wrong'])


with Order(CONFIG, WLR_HEADLESS_OUTPUTS='1', WAYLAND_DEBUG='server') as stage:
    {'swaps': swaps, 'cases': cases, 'walk': walk}[sys.argv[1]](stage)  # each one is a test of its own
