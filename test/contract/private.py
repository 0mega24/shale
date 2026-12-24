#!/usr/bin/env python3
"""A window with the rule capture=off is on the monitor and black in each picture of it (shale-t26a.7)."""
import os
import signal
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG  # noqa: E402
from stage import FAKES, Stage  # noqa: E402

BLACK, GREY, WHITE = '000000', '808080', 'ffffff'  # nothing, a Wayland client, an X11 client
LEFT, RIGHT = 'HEADLESS-1', 'HEADLESS-2'
CONFIG = '''profile("slow", {close = {duration_ms = 600000, opacity_from = 1, opacity_to = 0.99}})
config{["animation.profile"] = "none", ["blur.enabled"] = true, ["blur.passes"] = 2,
       ["blur.radius"] = 4, ["blur.noise"] = 0, ["zoom.max"] = 8}
workspace("home", {"HEADLESS-1"}) workspace("away", {"HEADLESS-1"}) workspace("right", {"HEADLESS-2"})
'''


class Monitors(Stage):
    def __init__(self):
        super().__init__(CONFIG, WLR_HEADLESS_OUTPUTS='3')
        if FAKES:  # the release build takes no shim: there only the pictures are tested
            self.env['LD_PRELOAD'] += ':' + os.environ['MONITOR_MEMORY_SO']
            self.env['MONITOR_MEMORY'] = str(self.path)

    def shown(self, monitor, x, y, w, h):
        """The color on the monitor itself."""
        path, *numbers = (self.path/monitor).read_text().split()
        offset, stride, _, _ = map(int, numbers)
        try:
            with open(path, 'rb') as memory:
                rows = [os.pread(memory.fileno(), w * 4, offset + row * stride + x * 4) for row in range(y, y + h)]
        except OSError:
            return 'gone'
        colors = {row[i:i + 3][::-1].hex() for row in rows for i in range(0, w * 4, 4)}
        return colors.pop() if len(colors) == 1 else 'mixed'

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
    stage.ipc('rule', '-a', 'x', 'capture=off')
    recorded(BLACK)
    stage.wait(lambda: recorder.take('capture-stopped x'), 'the end of the capture of the window')
    recorder('capture', 'x')
    stage.wait(lambda: recorder.take('capture-stopped x'), 'no capture of the window')
    assert 'captured x' not in recorder.events, recorder.events
    around(stage, 'with the rule', 'x', BLACK, WHITE)
    assert stage.copied(LEFT, '--region', *stage.box('x'), '--area', 0, 0, 20, 20) == BLACK
    stage.ipc('rule', '-r', 'all')
    recorded(WHITE)
    recorder('capture', 'x')
    stage.wait(lambda: recorder.take('captured x'), 'a picture of the window')
    damage.kill()
    damage.wait()
    recorder.kill()

    # A value that is no boolean is a mistake, and hides. The first rule with the option counts
    for rules, picture in (((('x', 'capture=maybe'),), BLACK), ((('x', 'capture=on'), ('*', 'capture=off')), WHITE)):
        for rule in rules:
            stage.ipc('rule', '-a', *rule)
        stage.check(rules, stage.box('x'), picture, WHITE)
        stage.ipc('rule', '-r', 'all')

    # The rule is of a title
    a = stage.open('a')
    stage.do('node a -t floating; node a -z right -300 0; node a -z bottom 0 -400')
    stage.ipc('rule', '-a', '*:*:secret*', 'capture=off')
    around(stage, 'with another title', 'a', GREY, GREY)
    a('title', 'a', 'secret1')
    around(stage, 'with the title of the rule', 'a', BLACK, GREY)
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
    outside = stage.box('a', stage.windows()['a']['box']['width'] + 20, 50)
    stage.ipc('rule', '-r', 'all')
    stage.check('without a rule', outside, GREY)
    stage.ipc('rule', '-a', '[ax]', 'capture=off')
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
    stage.ipc('rule', '-a', 'x', 'capture=off')
    stage.check('in the Overview with the rule', middle, BLACK, WHITE)
    stage.ipc('rule', '-r', 'all')
    stage.ipc('rule', '-a', 'another', 'capture=off')
    stage.check('in the Overview without the rule again', middle, WHITE)
    stage.ipc('rule', '-a', 'x', 'capture=off')
    stage.ipc('overview', 'close')
    stage.ipc('overview', 'open')
    stage.check('in a new Overview', middle, BLACK, WHITE)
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
    stage.ipc('rule', '-a', 'x', 'capture=off')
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


def neighbours(stage, x):
    """Another window over it, solid and as a blurred glass."""
    c = stage.open('c', fixed=True)
    stage.node('c', '-f')
    assert stage.at('c') == stage.at('x'), stage.windows()
    stage.check('a window over it', stage.box('c'), GREY)
    stage.node('x', '-f')
    stage.check('and under it', stage.box('x'), BLACK, WHITE)
    stage.do('node c -v 100 0; node c -f')
    for xray in ('off', 'on'):
        stage.ipc('rule', '-r', 'all')
        stage.ipc('rule', '-a', 'c', 'opacity=0.5', 'blur=on', f'blur_xray={xray}')
        edge = stage.box('x', 202, 60, 4, 4)  # white of the window beside it, by the blur
        plain = stage.look(LEFT, *stage.box('x', 280, 60, 4, 4))
        lit = stage.look(LEFT, *edge)
        assert (lit != plain) == (xray == 'off'), f'xray {xray}: {lit} next to the window, {plain} away from it'
        stage.ipc('rule', '-a', 'x', 'capture=off')
        glass = stage.box('x', 150, 60, 4, 4)
        for what, area, black in (('on it', glass, True), ('next to it', edge, False),
                                  ('away from it', stage.box('x', 280, 60, 4, 4), False)):
            colors = set(stage.pictures(LEFT, *area).values())
            assert colors == {BLACK if black else plain}, f'glass {what}, xray {xray}: {colors}, and {plain} away from it'
            assert not FAKES or stage.shown(LEFT, *area) != BLACK, f'glass {what} on the monitor'
    # A solid window over it hides it from the monitor, but not from the blur of the glass between them
    o = stage.open('o', fixed=True)
    stage.do(f'node o -v {stage.at("x")[0] - stage.at("o")[0]} {stage.at("x")[1] - stage.at("o")[1]}')
    for up in (0, stage.windows()['x']['box']['height'] // 2):  # all of it, and the half that is next to the glass
        stage.do(f'node o -v 0 {-up}; node x -f; node c -f; node o -f')
        for scale in (1, 1.5):
            stage.ipc('monitor', LEFT, '--scale', scale)
            area = stage.in_buffer(LEFT, *stage.box('x', 202, 60, 4, 4))
            stage.ipc('rule', '-r', 'all')
            stage.ipc('rule', '-a', 'c', 'opacity=0.5', 'blur=on', 'blur_xray=off')
            assert set(stage.pictures(LEFT, *area).values()) != {plain}, f'{up} px free, scale {scale}: the glass shows nothing of x'
            stage.ipc('rule', '-a', 'x', 'capture=off')
            got = set(stage.pictures(LEFT, *area).values())
            assert got == {plain}, f'x under a solid window, {up} px of it free, scale {scale}: the glass next to it is {got}, not {plain}'
        stage.ipc('monitor', LEFT, '--scale', '1')
    stage.do(f'node o -v 0 {up}; node x -f; node o -f; node c -f')
    recorder = stage.client()
    recorder('watch', LEFT, '0', '0', '4', '4')
    stage.wait(lambda: any('watch' in event for event in recorder.events), 'the recording')
    c('draw', 'c')
    stage.still()
    blur, = (node for node in stage.query('--blur')['nodes'] if node.get('app_id') == 'c')
    assert blur['live'], f'a solid window between them ends the reach: {blur}'
    recorder.kill()
    o('close', 'o')
    # On two monitors, and only one is recorded: the glass has one way for both, or they would draw without an end
    stage.ipc('rule', '-r', 'all')
    stage.ipc('rule', '-a', 'c', 'opacity=0.5', 'blur=on', 'blur_xray=off')
    stage.ipc('rule', '-a', 'x', 'capture=off')
    stage.do(f'node x -v {1100 - stage.at("x")[0]} 0; node c -v {1200 - stage.at("c")[0]} 0; node c -f')
    recorder = stage.client()
    recorder('watch', LEFT, '0', '0', '4', '4')
    stage.wait(lambda: recorder.take(f'watch {LEFT} {GREY}'), 'the recording')
    c('draw', 'c')
    stage.still()
    recorder.kill()
    stage.still()
    c('close', 'c')


def bars(stage, x):
    """A bar as that of lattice: a strip, a glass and much transparent room over the windows. Only the private window is
    black, the glass shows nothing of it, and is as before when nobody takes a picture any more (shale-hu34)."""
    width = stage.windows()['x']['box']['width']
    left, top = stage.at('x', 0, 0)
    stage.do(f'node x -v {500 - left} {40 - top}')
    stage.open('n', program='X11_TEST_CLIENT_BIN', fixed=True)
    left, top = stage.at('n', 0, 0)
    stage.do(f'node n -v {500 - width - 6 - left} {40 - top}')
    bar = stage.start('bar')
    bar('layer', 'bar', 'top', '141', 'bar')
    near, far = (500 + width + 4, 56, 1, 1), (1100, 56, 1, 1)  # of the glass: next to the window, and away from it

    def glass_is(live, why):
        if FAKES:
            stage.until(lambda: (stage.shown(LEFT, *near) != stage.shown(LEFT, *far)) == live,
                        lambda: f'{why}: the glass is {stage.shown(LEFT, *near)}, and {stage.shown(LEFT, *far)} away')

    for strength, xray in (('10', 'auto'), ('3', 'off')):
        stage.ipc('rule', '-r', 'all')
        stage.ipc('rule', '-a', 'bar', 'blur=on', f'blur_xray={xray}', 'blur_ignore_transparent=on',
                  f'blur_strength={strength}')
        glass_is(True, f'strength {strength}')
        plain = stage.look(LEFT, *far)
        assert stage.look(LEFT, *near) != plain, 'without the rule the glass shows the window next to it'
        stage.ipc('rule', '-a', 'x', 'capture=off')
        for what, area, color in (('the window', (504, 70, 40, 60), BLACK), ('the strip over it', (504, 4, 40, 24), GREY),
                                  ('the strip beside it', (460, 4, 36, 24), GREY), ('the neighbour', (460, 70, 30, 60), WHITE),
                                  ('the desktop', (500 + width + 2, 70, 30, 60), GREY), ('the glass', near, plain)):
            glass_is(True, f'strength {strength}, before a picture')
            got = stage.pictures(LEFT, *area)
            assert set(got.values()) == {color}, f'strength {strength}, {what}: {got}, not {color}'
        recorder = stage.client()
        recorder('watch', LEFT, *map(str, near))
        stage.wait(lambda: recorder.take(f'watch {LEFT} {plain}'), lambda: f'the recording, not {recorder.events}')
        stage.still()
        for _ in range(3):  # new content of the bar
            bar('draw', 'bar')
        stage.still()
        assert not [event for event in recorder.events if 'watch' in event], f'the glass changed: {recorder.events}'
        recorder.kill()
        glass_is(True, 'after the recording')
    # A mirror takes the frame of the monitor and is no picture
    stage.ipc('monitor', RIGHT, '--mirror', LEFT)
    bar('draw', 'bar')
    stage.still()
    glass_is(True, 'with a mirror')
    # Corners that are cut are no picture either
    stage.ipc('monitor', RIGHT, '--mirror', 'off')
    stage.ipc('config', 'corner.radius', '12')
    stage.still()
    bar('draw', 'bar')
    stage.still()
    glass_is(True, 'with round corners')


def appears(stage, x):
    """Two recordings run while a private window comes. It is in no picture, also not in the first one that has it."""
    a = stage.open('a', fixed=True)
    stage.do('node a -v 300 0')
    place = [str(n) for n in stage.box('x')]

    def close():
        x('close', 'x')
        stage.until(lambda: 'x' not in stage.windows(), 'the end of the window')

    def rule_and_open():
        stage.ipc('rule', '-a', 'x', 'capture=off')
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
        stage.wait(lambda: any('watch' in event and GREY not in event for event in recorder.events), 'the window')
        a('draw', 'a')
        stage.wait(lambda: a.take('frame a'), 'a frame')
        assert next(color for color in colors if color != GREY) == BLACK, f'{what}: in wlr-screencopy'
        assert recorder.take(f'watch {LEFT} {BLACK}') and not recorder.take(f'watch {LEFT} {WHITE}'), (what, recorder.events)
        damage.kill()
        damage.wait()
        recorder.kill()


def moves(stage, x):
    """A recorder gets a copy of only what changed. The window moves while a cursor of 8x16 pixels blinks in another."""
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
        around(stage, f'step {step}', 'x', BLACK, WHITE)


def shapes(stage, x):
    stage.do('node x -v -300 -200')
    for scale, transform in ((2, 'normal'), (1, '90'), (1.5, '180'), (1.25, '270'), (1, 'normal')):
        stage.ipc('monitor', LEFT, '--scale', str(scale), '--transform', transform)
        around(stage, f'scale {scale}, transform {transform}', 'x', BLACK, WHITE)


def zoom(stage, _):
    """The edge of the window, also the part of a pixel next to it that the filter mixes with it."""
    for scale, transform in ((1, 'normal'), (1.5, '90'), (1.25, '180')):
        stage.ipc('monitor', LEFT, '--scale', str(scale), '--transform', transform)
        stage.measure()
        x, y = stage.at('x', 0, 0)
        stage.do(f'node x -v {160 - x} {160 - y}')  # whole pixels at each scale, with room on the glass
        for level in (1.5, 4, 8):
            what = f'zoom {level}, scale {scale}, transform {transform}'
            px, py = stage.at('x', 10, 8)
            stage.move(px, py)
            stage.ipc('monitor', LEFT, '--zoom', str(level))
            left, top = px - 10 * level, py - 8 * level  # the pointer stays where it is on the glass
            mixed = level / 2 / scale
            high = 6 * level
            stage.check(f'{what}, in it', (left + level, top + level, 4 * level, 4 * level), BLACK, WHITE)
            for name, area in (('left', (left - mixed, top, 3 * mixed, high)), ('top', (left, top - mixed, high, 3 * mixed))):
                got = set(stage.pictures(LEFT, *stage.in_buffer(LEFT, *area)).values())
                assert got == {BLACK}, f'{what}: its {name} edge is {got}'
            stage.check(f'{what}, next to it', (left - 40, top, 20, 20), GREY)
            stage.ipc('monitor', LEFT, '--zoom', 'off')
            stage.check(f'{what}, and off', stage.box('x', 4, 4, 4, 4), BLACK, WHITE)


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
    stage.ipc('rule', '-a', 'pad', 'state=scratch', 'capture=off')
    stage.start('pad')('open', 'pad')
    stage.ipc('scratchpad', 'toggle', 'pad')
    stage.check('a scratchpad', (630, 350, 20, 20), BLACK, GREY)
    stage.ipc('scratchpad', 'hide', 'pad')
    place = stage.box('x')
    stage.ipc('config', 'animation.profile', 'slow')
    x('close', 'x')
    stage.until(lambda: 'x' not in stage.windows(), 'the end of the window')
    stage.check('a closed window that fades', place, BLACK, WHITE)


PARTS = {part.__name__: part for part in (rules, copies, neighbours, bars, appears, moves, shapes, zoom, ends)}


def main(stage, part):
    stage.ipc('monitor', RIGHT, '-f')
    stage.start('right')('layer', 'right', 'background', '0')
    stage.ipc('monitor', LEFT, '-f')
    stage.start('left')('layer', 'left', 'background', '0')
    stage.x11_display()
    x = stage.open('x', program='X11_TEST_CLIENT_BIN', fixed=True)
    around(stage, 'without a rule', 'x', WHITE, WHITE)
    if part != 'rules':
        stage.ipc('rule', '-a', 'x', 'capture=off')
    PARTS[part](stage, x)


with Monitors() as stage:
    main(stage, sys.argv[1])
