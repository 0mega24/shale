#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A window with the rule private is on the monitor and in no picture of it: private=hide shows what is behind it, and
private=black is black.

private.py PART [hide|black], or private.py matrix THIRD"""
import itertools
import os
import signal
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, share  # noqa: E402
from stage import FAKES, Stage  # noqa: E402

BLACK, GREY, WHITE = '000000', '808080', 'ffffff'  # nothing, a Wayland client, an X11 client
LEFT, RIGHT = 'HEADLESS-1', 'HEADLESS-2'
PART, KIND = (*sys.argv[1:], 'hide')[:2]
RULE, HIDDEN = ('private=black', BLACK) if KIND == 'black' else ('private=hide', GREY)  # in a picture, over the grey background
CONFIG = '''animation("stands", {geometry = {tracks = {"scale"}, duration_ms = 600000}})
animation("slow", {close = {duration_ms = 600000, opacity_from = 1, opacity_to = 0.99}})
animation("change", {show = {duration_ms = 300, curve = "linear"}})
animation("long", {show = {duration_ms = 100000000, curve = "linear"}})
config{["animation.profile"] = "none", ["blur.enabled"] = true, ["blur.passes"] = 2,
       ["blur.radius"] = 4, ["blur.noise"] = 0, ["zoom.max"] = 8}
workspace("home", {"HEADLESS-1"}) workspace("away", {"HEADLESS-1"}) workspace("right", {"HEADLESS-2"})
'''


class Monitors(Stage):
    def __init__(self):
        super().__init__(CONFIG, WLR_HEADLESS_OUTPUTS='3')
        self.watch_glass()  # in the release build only the pictures are tested

    def whole(self, monitor):
        """All that the monitor shows."""
        path, *numbers = (self.path/monitor).read_text().split()
        offset, stride, _, height = map(int, numbers)
        with open(path, 'rb') as memory:
            return os.pread(memory.fileno(), stride * height, offset)

    def copied(self, monitor, *options):
        """The color in a picture of wlr-screencopy."""
        done = subprocess.run([os.environ['SCREENCOPY_CLIENT_BIN'], monitor, *map(str, options)], env=self.env,
                              capture_output=True, text=True, timeout=HANG)
        assert done.returncode == 0, done
        return done.stdout.split()[-1]

    def pictures(self, monitor, *area):
        return {'ext-image-copy-capture': self.look(monitor, *area),
                'wlr-screencopy': self.copied(monitor, '--area', *area)}

    def check(self, what, area, picture, shown=None, monitor=LEFT):
        """The color of an area in each picture and on the monitor, once the clients have drawn."""
        want = shown or picture
        area = self.in_buffer(monitor, *area)
        if FAKES:
            self.until(lambda: self.shown(monitor, *area) == want,
                       lambda: f'{what}: {area} is {self.shown(monitor, *area)} on the monitor, not {want}')
        else:
            self.until(lambda: self.look(monitor, *area) == picture, f'{what}: {area} to be {picture}')
        got = self.pictures(monitor, *area)
        assert set(got.values()) == {picture}, f'{what}: {area} of the picture is {got}, not {picture}'

    def box(self, name, dx=0, dy=0, w=20, h=20):
        x, y = self.at(name, dx, dy)
        return x, y, w, h


def around(stage, what, name, picture, color):
    """The window at each corner, and what is next to it."""
    w, h = (stage.windows()[name]['box'][k] for k in ('width', 'height'))
    for x, y in ((4, 4), (w - 24, 4), (4, h - 24), (w - 24, h - 24)):
        stage.check(f'{what}, in {name}', stage.box(name, x, y), picture, color)
    for x, y in ((-24, 4), (w + 4, 4), (4, -24), (4, h + 4)):
        stage.check(f'{what}, next to {name}', stage.box(name, x, y), GREY)


def rules(stage, x):
    """The rule comes and goes, also while something records."""
    # Recorders that run while the rule comes and goes
    recorder = stage.client()
    recorder('watch', LEFT, *map(str, stage.box('x')))
    recorder('capture', 'x')
    damage = subprocess.Popen([os.environ['SCREENCOPY_CLIENT_BIN'], LEFT, '--damage', '--area', *map(str, stage.box('x')),
                               '--frames', '100000'], env=stage.env, stdout=subprocess.PIPE, text=True)

    def recorded(color):
        stage.wait(lambda: recorder.take(f'watch {LEFT} {color}'), f'the recording to be {color}')
        while (line := damage.stdout.readline()) != f'color {color}\n':
            assert line, 'the recorder ended'
    recorded(WHITE)
    stage.wait(lambda: recorder.take('captured x'), 'a picture of the window')
    stage.ipc('rule', '-a', 'x', RULE)
    recorded(HIDDEN)
    stage.wait(lambda: recorder.take('capture-stopped x'), 'the end of the capture of the window')
    recorder('capture', 'x')
    stage.wait(lambda: recorder.take('capture-stopped x'), 'no capture of the window')
    assert 'captured x' not in recorder.events, recorder.events
    around(stage, 'with the rule', 'x', HIDDEN, WHITE)
    assert stage.copied(LEFT, '--region', *stage.box('x'), '--area', 0, 0, 20, 20) == HIDDEN
    stage.ipc('rule', '-r', 'all')
    recorded(WHITE)
    recorder('capture', 'x')
    stage.wait(lambda: recorder.take('captured x'), 'a picture of the window')
    damage.kill()
    damage.wait()
    recorder.kill()

    # The first rule with the option counts
    stage.ipc('rule', '-a', 'x', 'private=false')
    stage.ipc('rule', '-a', '*', RULE)
    stage.check('the first rule', stage.box('x'), WHITE, WHITE)
    stage.ipc('rule', '-r', 'all')

    # The second drawing fails: black, never the window
    if FAKES and KIND == 'off':
        stage.ipc('rule', '-a', 'x', RULE)
        recorder = stage.client()  # so the next picture is made of the last one
        recorder('watch', LEFT, *map(str, stage.box('x')))
        around(stage, 'with a second drawing', 'x', GREY, WHITE)
        (stage.path/'no-second').touch()
        around(stage, 'without a second drawing', 'x', BLACK, WHITE)
        (stage.path/'no-second').unlink()
        around(stage, 'with it again', 'x', GREY, WHITE)
        recorder.kill()
        stage.ipc('rule', '-r', 'all')

    # The rule is of a title
    a = stage.open('a')
    stage.do('node a -t floating; node a -z right -300 0; node a -z bottom 0 -400')
    stage.ipc('rule', '-a', '*:*:secret*', RULE)
    around(stage, 'with another title', 'a', GREY, GREY)
    a('title', 'a', 'secret1')
    around(stage, 'with the title of the rule', 'a', HIDDEN, GREY)
    a('title', 'a', 'other')
    around(stage, 'with another title', 'a', GREY, GREY)
    a('close', 'a')
    stage.ipc('rule', '-r', 'all')


def copies(stage, x):
    """What a window shows outside its own box. The desktop is black, so what is grey or white is there."""
    stage.named['left']('close', 'left')
    a = stage.open('a')
    stage.do('node a -t floating; node a -z right -900 0; node a -z bottom 0 -400; node a -v -20 0; rest')
    a('popup', 'p', 'a', str(stage.windows()['a']['box']['width'] - 40), '40', '140', '60')
    blocks = KIND == 'black'
    outside = stage.box('a', stage.windows()['a']['box']['width'] + 20, 50)
    stage.ipc('rule', '-r', 'all')
    stage.check('without a rule', outside, GREY)
    stage.ipc('rule', '-a', '[ax]', RULE)
    stage.check('a popup of a private window', outside, BLACK, GREY)
    a('close', 'p')
    stage.check('no popup', outside, BLACK)
    a('listen', 'pointer', 'drag')
    stage.move(*stage.at('a'))
    stage.press()
    a('sync')
    a('drag', 'a', 'icon')
    stage.move(900, 100)
    stage.check('what is dragged out of a private window', (920, 120, 16, 16), BLACK, GREY)  # beside the pointer
    stage.release()
    a('close', 'a')

    # An X11 menu is a window without a parent here; only the process tells whose it is
    menu = 60, 70, 20, 20
    x('open', 'menu', 'menu')
    stage.check('a menu of a private window', menu, BLACK, WHITE)
    x('close', 'menu')
    stage.check('no menu', menu, BLACK)
    other = stage.client('X11_TEST_CLIENT_BIN')
    other('open', 'menu', 'menu')
    stage.check('a menu of another program', menu, WHITE)
    other('close', 'menu')

    # The Overview shows it on the monitor
    middle = 630, 350, 20, 20
    stage.ipc('rule', '-r', 'all')
    stage.ipc('overview', 'open')
    stage.check('in the Overview without the rule', middle, WHITE)
    stage.ipc('rule', '-a', 'x', RULE)
    empty = BLACK if blocks else stage.look(LEFT, 450, 350, 20, 20)
    stage.check('in the Overview with the rule', middle, empty, WHITE)
    stage.ipc('rule', '-r', 'all')
    stage.ipc('rule', '-a', 'another', RULE)
    stage.check('in the Overview without the rule again', middle, WHITE)
    stage.ipc('rule', '-a', 'x', RULE)
    stage.ipc('overview', 'close')
    stage.ipc('overview', 'open')
    stage.check('in a new Overview', middle, empty, WHITE)
    stage.ipc('overview', 'close')

    # A mirror. It is no monitor for a client, but a recording that ran before can go on
    recorder = stage.client()
    recorder('watch', RIGHT, *map(str, stage.box('x')))
    stage.wait(lambda: recorder.take(f'watch {RIGHT} {GREY}'), 'the recording')
    stage.ipc('monitor', RIGHT, '--mirror', LEFT)
    if FAKES:
        stage.until(lambda: stage.shown(RIGHT, *stage.box('x')) == WHITE, 'the mirror to show the window')
    stage.wait(lambda: recorder.take(f'watch {RIGHT} {BLACK}'), lambda: f'the recording of the mirror, not {recorder.events}')
    assert f'watch {RIGHT} {WHITE}' not in recorder.events, recorder.events
    stage.ipc('rule', '-r', 'all')
    stage.wait(lambda: recorder.take(f'watch {RIGHT} {WHITE}'), 'the mirror in the recording')
    # A busy recorder misses a frame. It gets the last picture when it asks, also when nothing draws any more
    recorder('sync')
    stage.still()
    os.kill(recorder.process.pid, signal.SIGSTOP)
    stage.ipc('rule', '-a', 'x', RULE)
    stage.still()
    stage.ipc('rule', '-r', 'all')
    stage.still()
    os.kill(recorder.process.pid, signal.SIGCONT)
    stage.wait(lambda: recorder.take(f'watch {RIGHT} {BLACK}'), 'the picture that the busy recorder waited for')
    stage.wait(lambda: recorder.take(f'watch {RIGHT} {WHITE}'), 'the picture that the busy recorder missed')
    stage.ipc('monitor', RIGHT, '--mirror', 'off')
    recorder.kill()

    # Alone on its monitor, without the pointer, a window can be the frame itself. That is no picture for a mirror
    stage.ipc('monitor', RIGHT, '--mirror', LEFT)
    stage.move(stage.width - 100, 300)
    alone = stage.open('alone')
    stage.node('alone', '-t', 'fullscreen')
    stage.settle()
    alone('blink', 'alone')
    if FAKES:
        stage.until(lambda: stage.shown(RIGHT, 41, 41, 6, 6) == WHITE, 'the mirror to show the fullscreen window')


def matrix(stage, x):
    """Whole pictures, with a second private window of the other kind. What is in x and k changes nothing in them, without x they
    are the same, and k is as a black window. A recording runs all the time, so each picture has only what changed. A run can
    take a part of the looks."""
    for key, value in ('border_width', '3'), ('focused_border_color', '#4080c0'), ('unfocused_border_color', '#4080c0'):
        stage.ipc('config', key, value)
    k, n = (stage.start(name, program='X11_TEST_CLIENT_BIN') for name in 'kn')
    for client, name, color in (k, 'k', 'ff00ff'), (n, 'n', '0040ff'), (x, 'x', 'ffffff'):
        client('open', name, 'fixed')
        client('color', name, color)
    stage.open('c', fixed=True)  # a glass
    stage.start('bar')('layer', 'bar', 'top', '141', 'bar')
    stage.until(lambda: {'k', 'n'} <= stage.windows().keys(), 'the windows')
    recorder = stage.client()
    recorder('watch', LEFT, '0', '0', '4', '4')

    def rules(blur, private=True):
        stage.ipc('rule', '-r', 'all')
        stage.ipc('rule', '-a', '[cb]*', 'opacity=0.5', 'blur=on', *blur)
        if private:
            stage.ipc('rule', '-a', 'x', 'private=hide')
            stage.ipc('rule', '-a', 'k', 'private=black')

    def picture():
        stage.settle()
        return stage.capture(LEFT)

    def there_and_back():
        for dx, dy in (30, 20), (-30, -20):
            stage.pointer_by(str(dx), str(dy))
            stage.settle()

    def recolor(client, name, color):
        """The same, and the monitor shows it."""
        before = stage.whole(LEFT) if FAKES else None
        client('color', name, color)
        client('sync')
        if FAKES:
            stage.until(lambda: stage.whole(LEFT) != before, f'{name} to be {color} on the monitor')

    def size_in_x(client, name):
        client('stack')
        sizes = {event.split()[1]: event.split()[4:] for event in client.events if event.startswith('stack ')}
        client.events = [event for event in client.events if not event.startswith('stack ')]
        return tuple(map(int, sizes[name]))

    def same(what, one, other):
        if one != other:
            pixels, others = one[2], other[2]
            wrong = [i for i in range(0, len(pixels), 3) if pixels[i:i + 3] != others[i:i + 3]]
            y, x = divmod(wrong[0] // 3, one[0])
            raise AssertionError(f'{what}: {len(wrong)} pixels differ, first at {x},{y}: '
                                 f'{pixels[wrong[0]:][:3].hex()} and {others[wrong[0]:][:3].hex()}')

    live = 'blur_xray=off',
    monitor = ('monitor', LEFT)
    looks = {  # name: the options of the glass, and the commands before and after
        'plain': (live, (), ()),
        'round corners and shadows, as all below': (live, (('config', 'corner.radius', '12'), ('config', 'shadow.enabled', 'true')), ()),
        'the blur of the background': (('blur_xray=on',), (), ()),
        'a weak blur of what is not transparent': ((*live, 'blur_strength=3', 'blur_ignore_transparent=on'), (), ()),
        'scale 1.5, turned': (live, ((*monitor, '--scale', '1.5', '--transform', '90'),), ()),
        'scale 1.25, turned': (live, ((*monitor, '--scale', '1.25', '--transform', '270'),), ()),
        'scale 2, upside down, with underscan': (
            live, ((*monitor, '--scale', '2', '--transform', '180'), ('config', '-m', LEFT, 'underscan.left', '30')),
            ((*monitor, '--scale', '1', '--transform', 'normal'), ('config', '-m', LEFT, 'underscan.left', '0'))),
        'zoom 1.1': (live, ((*monitor, '--zoom', '1.1'),), ()),
        'zoom 3': (live, ((*monitor, '--zoom', '3'),), ()),
        'zoom 1.5, scale 1.5, turned': (live, ((*monitor, '--scale', '1.5', '--transform', '90', '--zoom', '1.5'),), ()),
        'zoom 8, scale 1.25, upside down': (live, ((*monitor, '--scale', '1.25', '--transform', '180', '--zoom', '8'),),
                                            ((*monitor, '--scale', '1', '--transform', 'normal', '--zoom', 'off'),)),
        'the Overview': (live, (('overview', 'open'),), (('overview', 'close'),)),
        'tiled': (live, [('node', stage.windows()[name]['id'], '-t', 'tiled') for name in 'xk'], ()),
    }
    def new_settings():
        """x covers the monitor, so only the picture shows the blurs. No other window gets a new size: it would not draw."""
        rules(live)
        stage.node('x', '-t', 'fullscreen')
        first = picture()
        for change in (('config', 'blur.radius', '7'), ('config', 'blur.passes', '3'), ('config', 'blur.saturation', '2'),
                       ('config', 'corner.radius', '4'), ('rule', '-a', 'bar', 'blur=on', 'blur_strength=3', *live)):
            stage.ipc(*change)
            covered = picture()
            assert covered != first, f'{change} changes nothing here'
            stage.node('x', '-w', 'away')
            same(f'below a fullscreen x: {" ".join(change)}', covered, picture())
            stage.node('x', '-w', 'home')
            first = covered
        stage.node('x', '-t', 'floating')

    orders = 'nkxc', 'xnck', 'kcxn'  # from the bottom
    mine = share(looks)
    for look, (blur, before, after) in looks.items():
        if look not in mine:  # another part does it: only what it leaves behind
            for command in *before, *after:
                stage.ipc(*command)
            continue
        if look == 'tiled':
            new_settings()
        for command in before:
            stage.ipc(*command)
        if look == 'tiled':  # Xwayland shows old buffers for a while. What X paints after the new size is in none of them.
            stage.ipc('rule', '-r', 'all')
            for client, name, color in (x, 'x', WHITE), (k, 'k', 'ff00ff'):
                w, h = (stage.windows()[name]['box'][side] for side in ('width', 'height'))
                stage.until(lambda: size_in_x(client, name) == (w - 6, h - 6), f'X to have the new size of {name}')  # without the borders
                for paint in '00ffff', color:
                    client('color', name, paint)
                    stage.check(f'{name}, tiled', stage.box(name, w - 40, h - 40), paint)
        for order in orders:
            what = f'{look}, {order}'
            if look not in ('the Overview', 'tiled'):
                stage.measure()
                box = next(m['box'] for m in stage.state().monitors.values() if m['connector'] == LEFT)
                for name, dx, dy in ('x', 0, 0), ('n', 120, 60), ('c', -90, 40), ('k', 60, -90):
                    left, top = stage.at(name, 0, 0)
                    stage.do(f'node {name} -v {box["x"] + 200 + dx - left} {100 + dy - top}')
                stage.do('; '.join(f'node {name} -f' for name in order))
                stage.move(box['x'] + 206, 106)  # the zoom shows the edges here
            rules(blur)
            walks = order == orders[0] and look not in ('the Overview', 'tiled')
            if walks:  # the zoom follows a pointer at the edge of its view, so only the second way back ends where it began
                there_and_back()
            first = picture()
            if walks:
                there_and_back()
                same(f'{what}: the pointer went and came back', first, picture())
            recolor(x, 'x', 'ff0000')
            recolor(k, 'k', '00ff00')
            same(f'{what}: other colors', first, picture())
            if look not in ('the Overview', 'tiled'):
                stage.node('x', '-w', 'away')
                same(f'{what}: without x', first, picture())
                stage.node('x', '-w', 'home')
            rules(blur, private=False)
            stage.ipc('rule', '-a', 'x', 'private=hide')
            recolor(k, 'k', '000000')
            same(f'{what}: a black window', first, picture())
            recolor(x, 'x', 'ffffff')
            recolor(k, 'k', 'ff00ff')
        for command in after:
            stage.ipc(*command)
    stage.still()
    recorder.kill()


def appears(stage, x):
    """Two recordings run while a private window comes. It is in no picture, also not in the first one that has it."""
    a = stage.open('a', fixed=True)
    stage.do('node a -v 300 0')
    place = [str(n) for n in stage.box('x')]

    def close():
        x('close', 'x')
        stage.until(lambda: 'x' not in stage.windows(), 'the end of the window')

    def rule_and_open():
        stage.ipc('rule', '-a', 'x', RULE)
        x('open', 'x', 'fixed')

    for what, hide, show in (
            ('it comes to the subspace', lambda: stage.node('x', '-w', 'away'), lambda: stage.node('x', '-w', 'home')),
            ('it opens', close, lambda: x('open', 'x', 'fixed')),
            ('it gets the rule and opens', lambda: (close(), stage.ipc('rule', '-r', 'all')), rule_and_open)):
        hide()
        recorder = stage.client()
        recorder('watch', LEFT, *place)
        stage.wait(lambda: recorder.take(f'watch {LEFT} {GREY}'), 'the recording')
        damage = subprocess.Popen([os.environ['SCREENCOPY_CLIENT_BIN'], LEFT, '--damage', '--area', *place,
                                   '--frames', '100000'], env=stage.env, stdout=subprocess.PIPE, text=True)
        colors = iter(line.split()[1] for line in damage.stdout if line.startswith('color'))
        assert next(colors) == GREY, what
        show()
        if FAKES:
            stage.until(lambda: stage.shown(LEFT, *map(int, place)) == WHITE, 'the window on the monitor')
        a('draw', 'a')
        stage.wait(lambda: a.take('frame a'), 'a frame')
        if KIND == 'black':
            stage.wait(lambda: recorder.take(f'watch {LEFT} {BLACK}'), lambda: f'{what}: black, not {recorder.events}')
            assert next(color for color in colors if color != GREY) == BLACK, f'{what}: in wlr-screencopy'
        else:
            stage.still()
            assert not [event for event in recorder.events if 'watch' in event], (what, recorder.events)
            assert next(colors) == GREY, f'{what}: in wlr-screencopy'
        damage.kill()
        damage.wait()
        recorder.kill()


def moves(stage, x):
    """A recorder gets a copy of only what changed. The window moves while a cursor of 8x16 pixels blinks in another."""
    stage.do('node x -t fullscreen; still; ipc config animation.profile stands; node x -t floating')
    time.sleep(.3)  # its client has answered, and the old picture stays
    stage.check('a window that shrinks', (100, 600, 20, 20), HIDDEN, WHITE)
    stage.do('ipc config animation.profile none; node x -t fullscreen; node x -t floating')
    a = stage.open('a', fixed=True)
    stage.do('node a -v -300 -200; node x -f')
    recorder = stage.client()
    recorder('watch', LEFT, *map(str, stage.box('a', 40, 40, 8, 16)))
    for step, (dx, dy) in enumerate(((30, 0), (0, 30), (-30, 30), (0, 0), (0, -60), (0, 0))):
        color = GREY if step % 2 else WHITE
        if dx or dy:
            stage.do(f'node x -v {dx} {dy}')
        a('blink', 'a')
        stage.wait(lambda color=color: recorder.take(f'watch {LEFT} {color}'), f'the recording of the cursor to be {color}')
        stage.check(f'step {step}, the cursor', stage.box('a', 40, 40, 8, 16), color)
        around(stage, f'step {step}', 'x', HIDDEN, WHITE)
    recorder.kill()


def edge(stage, x):
    """The last row and column of a monitor whose scale does not divide it: no wallpaper ends there. A window that reached
    over them is gone from them when it goes, and stays on them while something else draws."""
    a = stage.open('a', fixed=True)
    stage.do('node a -v -300 -200')
    for scale, turn in (('1.75', 'normal'), ('1.1', '180'), ('1.75', '90'), ('1.1', '270')):
        stage.ipc('monitor', LEFT, '--scale', scale, '--transform', turn)
        stage.measure()
        box = next(m['box'] for m in stage.state().monitors.values() if m['connector'] == LEFT)
        width, height = (1280, 720) if turn in ('normal', '180') else (720, 1280)
        right, bottom = box['x'] + box['width'], box['y'] + box['height']
        left, top = stage.at('x', 0, 0)
        stage.node('x', '-v', str(right - 100 - left), str(bottom - 100 - top))
        # In pixels of the glass, by hand: this row is not in the layout
        ends = {'normal': ((width - 1, height - 60, 1, 40), (width - 60, height - 1, 40, 1)),
                '180': ((0, 20, 1, 40), (20, 0, 40, 1)),
                '90': ((1280 - 1, 20, 1, 40), (1280 - 60, 0, 40, 1)),
                '270': ((0, 720 - 60, 1, 40), (20, 720 - 1, 40, 1))}[turn]

        def looks(what, picture, shown):
            for area in ends:
                stage.until(lambda: stage.shown(LEFT, *area) == shown,
                            lambda: f'{what}, scale {scale}, {turn}: {area} is {stage.shown(LEFT, *area)} on the monitor, not {shown}')
                got = stage.pictures(LEFT, *area)
                assert set(got.values()) == {picture}, f'{what}, scale {scale}, {turn}: {area} of the picture is {got}, not {picture}'
        looks('a window over the edge', BLACK, WHITE)
        for _ in range(4):  # more than the monitor has buffers
            a('blink', 'a')
            stage.settle()
            looks('something else draws', BLACK, WHITE)
        stage.node('x', '-w', 'away')
        stage.settle()
        looks('the window went', BLACK, BLACK)
        stage.node('x', '-w', 'home')


def border(stage, x):
    """A half-transparent border over a private window, at scales that are not whole. Where a border ends in the middle of a
    pixel, the scene draws the window one pixel further than its visible region."""
    stage.open('a')
    w, h = (stage.windows()['x']['box'][side] - 120 for side in ('width', 'height'))
    stage.node('a', '-t', 'floating')
    for command in ('corner.radius', '7'), ('focused_border_color', '#0000ff80'), ('unfocused_border_color', '#0000ff80'):
        stage.ipc('config', *command)
    wrong = []
    for scale, width in ('1.25', 2), ('1.5', 1), ('1.75', 2):
        stage.ipc('monitor', LEFT, '--scale', scale)
        stage.ipc('config', 'border_width', str(width))
        stage.measure()
        box = stage.windows()['a']['box']
        stage.node('a', '-z', 'right', str(w - box['width']), '0')
        stage.node('a', '-z', 'bottom', '0', str(h - box['height']))
        (left, top), (x_left, x_top) = stage.at('a', 0, 0), stage.at('x', 0, 0)
        stage.node('a', '-v', str(x_left + 40 - left), str(x_top + 40 - top))
        for step in range(4):  # each part of a pixel
            stage.node('a', '-v', '1', '1')
            color = ('00ff00', '00c800')[step % 2]
            x('color', 'x', color)
            x('sync')
            stage.settle()
            what = f'scale {scale}, border {width}, step {step}'
            columns, _, pixels = stage.capture(LEFT)
            green = [i // 3 for i in range(0, len(pixels), 3) if pixels[i + 1] > pixels[i] + 40]  # nothing else is
            if green:
                wrong.append(f'{what}: {len(green)} pixels of the window in the picture, first at {green[0] % columns},{green[0] // columns}')
            if FAKES:  # on the monitor each pixel of the border shows the window, as it is now
                box = stage.windows()['a']['box']
                l, t, right, bottom = stage.in_buffer(LEFT, *stage.at('a', 0, 0), box['width'], box['height'])
                for side, dx, dy, go_x, go_y in (('left', 0, bottom // 2, 1, 0), ('right', right - 1, bottom // 2, -1, 0),
                                                 ('top', right // 2, 0, 0, 1), ('bottom', right // 2, bottom - 1, 0, -1)):
                    line = [stage.shown(LEFT, l + dx + i * go_x, t + dy + i * go_y, 1, 1) for i in range(-6, 7)]
                    runs = [(key, len(list(same))) for key, same in itertools.groupby(line)]
                    if [key for key, _ in runs][::2] != [color, GREY] or len(runs) != 3 or runs[1][1] != int(width * float(scale) + .5):
                        wrong.append(f'{what}: on the monitor, {side}: {runs}')
    assert not wrong, '\n'.join(wrong)


def ends(stage, x):
    """The unlock makes no capture of a private window, and a closed one is private while it fades."""
    locker = stage.client()
    locker('lock')
    stage.wait(lambda: locker.take('locked'), 'the lock')
    locker('unlock')
    locker.kill()
    recorder = stage.client()
    recorder('capture', 'x')
    stage.wait(lambda: recorder.take('capture-stopped x'), 'no capture of the window')
    stage.ipc('rule', '-a', 'pad', 'state=scratchpad', RULE)
    stage.start('pad')('open', 'pad')
    stage.ipc('scratchpad', 'toggle', 'pad')
    stage.check('a scratchpad', (630, 350, 20, 20), HIDDEN, GREY)
    stage.ipc('scratchpad', 'hide', 'pad')
    place = stage.box('x')
    stage.ipc('config', 'animation.profile', 'slow')
    x('close', 'x')
    stage.until(lambda: 'x' not in stage.windows(), 'the end of the window')
    stage.check('a closed window that fades', place, HIDDEN, WHITE)


def changes(stage, x):
    """The workspace of a private window slides or fades away and comes back, also there and back in the middle. A recorder
    gets each frame, and none has a pixel of the window."""
    place = stage.box('x', 100, 75, 1, 1)
    recorder = stage.client()
    recorder('watch', LEFT, *map(str, place))
    stage.wait(lambda: recorder.take(f'watch {LEFT} {HIDDEN}'), 'the recording')
    got = set()
    for effect in ('slide', 'fade'):
        stage.ipc('config', 'animation.workspace_change', effect)
        stage.ipc('config', 'animation.profile', 'change')
        for names in (('away',), ('home',), ('away', 'home'), ('away', 'home', 'away'), ('home',)):
            for name in names:
                stage.ipc('subspace', '-f', name)
                time.sleep(.1)
            time.sleep(.5)
            recorder('sync')
            got |= {event.split()[-1] for event in recorder.events if event.startswith('watch')}
            assert got <= {HIDDEN, GREY}, f'{effect} to {names}: the recorder gets {got}'
        if not FAKES:
            continue
        # Half of the way. At this place the monitor shows something else before, there and after, so no wait takes an old frame
        area = (10 if effect == 'slide' else 630, 350, 20, 20)
        ends = {'away': GREY, 'home': GREY if effect == 'slide' else WHITE}
        half = [WHITE] if effect == 'slide' else ['bfbfbf', 'c0c0c0']  # over the grey background

        def reaches(colors, what, area=area, effect=effect):
            stage.until(lambda: stage.shown(LEFT, *area) in colors, lambda: f'{effect} {what}: {stage.shown(LEFT, *area)} on the monitor')
        stage.until(lambda: stage.shown(LEFT, *place) == WHITE, 'the window at its place')
        reaches([ends['home']], 'at rest')
        stage.ipc('config', 'animation.profile', 'long')
        for name in ('away', 'home'):
            stage.ipc('subspace', '-f', name)
            stage.fake('clock', 50000)
            reaches(half, f'to {name}')
            pictures = stage.pictures(LEFT, *area)
            assert set(pictures.values()) == {HIDDEN}, f'{effect} to {name}, half of the way: {pictures}'
            stage.fake('clock', 100001)
            reaches([ends[name]], f'to {name}, at the end')
    recorder.kill()


def covered(stage, x):
    """A window changes or goes away below a private one that covers it, so the monitor shows no change. The next picture does."""
    red, green, wrong = 'ff0000', '00ff00', []
    for state in 'floating', 'fullscreen':
        for what, step, color in (('hides', 'node k -g minimized=on', GREY), ('goes to another workspace', 'node k -w away', GREY),
                                  ('closes', 'k: close k', GREY), ('moves', 'node k -v 0 300; node x -f', GREY), ('draws', f'k: color k {green}', green)):
            stage.node('x', '-t', 'floating')
            stage.open('k', program='X11_TEST_CLIENT_BIN', fixed=True)  # as large as x, and in the same place
            place = stage.box('k', 40, 30)
            stage.do(f'k: color k {red}')
            stage.check('a window over x', place, red)
            stage.do(f'node x -f; node x -t {state}; rest')
            stage.check(f'{state}: before it {what}', place, HIDDEN if KIND == 'black' else red, WHITE)
            stage.still()
            stage.do(step)
            stage.still()
            got, want = stage.pictures(LEFT, *place), HIDDEN if KIND == 'black' else color
            if set(got.values()) != {want}:
                wrong.append(f'{state}: a window below {what}: {got}, not {want}')
            if what != 'closes':
                stage.do('k: close k')
            stage.until(lambda: 'k' not in stage.windows(), 'the end of the window')
    assert not wrong, '\n'.join(wrong)


def recorded(stage, x):
    """A client draws below a private window that covers it: with private=hide a recording shows that, and else nothing draws."""
    a = stage.open('a', fixed=True)
    stage.do('node x -f; rest')
    place = stage.box('a', 40, 40, 8, 16)

    def frames(monitor=LEFT):
        return stage.query('--perf')['monitors'][monitor]['frames_rendered']

    def nothing(what, command=None, name='a'):
        """The client draws and no monitor does: not one of them even looks whether it has to."""
        stage.still()
        before = stage.query('--perf')['frames']
        for _ in range(5):
            if command:
                stage.named[name](command, name)
            stage.named[name]('sync')
            time.sleep(.03)
        stage.still()
        assert (now := stage.query('--perf')['frames']) == before, f'{what}: {now - before} frames'
    nothing('without a recorder', 'blink')
    recorder = stage.client()
    recorder('watch', LEFT, *map(str, place))
    damage = subprocess.Popen([os.environ['SCREENCOPY_CLIENT_BIN'], LEFT, '--damage', '--area', *map(str, place),
                               '--frames', '100000'], env=stage.env, stdout=subprocess.PIPE, text=True)

    def shows(color):
        """The last picture of the recording."""
        stage.wait(lambda: [e for e in recorder.events if e.startswith('watch')][-1:] == [f'watch {LEFT} {color}'],
                   lambda: f'the recording to be {color}, after {recorder.events[-3:]}')
    shows(HIDDEN if KIND == 'black' else WHITE)  # after five blinks
    nothing('the client rests')
    nothing('a commit with nothing new', 'commit')
    if KIND == 'black':
        nothing('below a black window', 'blink')
    else:
        a.events.clear()
        for color in [GREY, WHITE] * 5:
            a('blink', 'a')
            shows(color)
            stage.wait(lambda: a.take('frame a'), 'the answer to its frame callback')
        stage.still()
        before, start = frames(), time.monotonic()
        a('play', 'a', '60', '60', 'blink')
        stage.wait(lambda: any(e.startswith('played a') for e in a.events), 'a client that waits for each frame')
        while time.monotonic() < start + 2:  # one that does not wait
            a('blink', 'a')
            a('sync')
        # wlr-screencopy gives no picture for a change between two requests, until the next frame
        while (line := damage.stdout.readline()) != f'color {GREY}\n':
            assert line, 'the recorder ended'
        most = 60 * (time.monotonic() - start) + 5
        assert 60 <= frames() - before <= most, f'{frames() - before} frames of the monitor, at most {most}'
        stage.open('k', program='X11_TEST_CLIENT_BIN', fixed=True)
        stage.do('node x -f; rest')
        nothing('below a public window too', 'blink')

        # The window between them goes, and the recording has the node of it in its last picture
        a('draw', 'a')
        stage.do('k: color k ff0000')
        shows('ff0000')
        stage.do('node k -g minimized=on')
        shows(GREY)
        stage.do('node k -g minimized=off; node x -f')
        shows('ff0000')
        stage.do('k: close k')
        shows(GREY)

        # Another monitor with a private window, and nobody records it
        stage.ipc('rule', '-a', 'y', RULE)
        stage.ipc('monitor', RIGHT, '-f')
        stage.open('b', fixed=True)
        stage.open('y', program='X11_TEST_CLIENT_BIN', fixed=True)
        stage.do('node y -f; rest')
        nothing('on the monitor that nobody records', 'blink', 'b')
        before = frames(RIGHT)
        a('blink', 'a')
        shows(WHITE)
        assert frames(RIGHT) == before, 'the other monitor draws for the recording'

        # The recording ends while a client waits, and the client goes on when it is on the monitor again
        damage.kill()
        recorder.kill()
        a.events.clear()
        nothing('after the recording', 'draw')
        assert 'frame a' not in a.events, 'a frame callback, and nobody sees the window'
        stage.do('node x -g minimized=on')
        stage.wait(lambda: a.take('frame a'), 'the answer on the monitor')
        stage.do('node x -g minimized=off; node x -f; rest')

        # A client that ends
        recorder = stage.client()
        recorder('watch', LEFT, *map(str, place))
        shows(GREY)
        a('blink', 'a')
        shows(WHITE)
        a.kill()
        shows(GREY)
        nothing('without the client', None, 'b')
    damage.kill()
    damage.wait()
    recorder.kill()


PARTS = {part.__name__: part for part in (rules, copies, matrix, appears, moves, edge, border, ends, changes, covered, recorded)}


def main(stage, part):
    stage.ipc('monitor', RIGHT, '-f')
    stage.start('right')('layer', 'right', 'background', '0')
    stage.ipc('monitor', LEFT, '-f')
    stage.start('left')('layer', 'left', 'background', '0')
    stage.x11_display()
    x = stage.open('x', program='X11_TEST_CLIENT_BIN', fixed=True)
    around(stage, 'without a rule', 'x', WHITE, WHITE)
    if part != 'rules':
        stage.ipc('rule', '-a', 'x', RULE)
    PARTS[part](stage, x)


with Monitors() as stage:
    main(stage, PART)
