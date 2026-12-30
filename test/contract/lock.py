#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""While the session is locked nothing reaches a window, and no picture shows one. Each way in is tried on
the open session, where the window must get it, and then in each state of the lock."""
import os
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed  # noqa: E402
from stage import FAKES, Stage  # noqa: E402
from wire import Wire  # noqa: E402

WINDOW, LOCK, BLACK, RED = '808080', '404040', '000000', 'ff0000'
KEY_A, KEY_B = 30, 48
HOME = (1900, 600)  # on the second monitor, which has no window
AREA = (0, 500, 280, 150)  # of each monitor: without the pointer and the X11 window


def click(name):
    def way(stage):
        stage.node(name, '-f')  # first: X11 gets the focus and the click on two ways
        stage.settle()
        stage.move(*stage.at(name))
        stage.press()
        stage.release()
        if name == 'x' and stage.opened:  # shale can hold the click until X has the new order
            client = stage.named['x']
            stage.wait(lambda: 'release x 10 10' in client.events, 'the click')
        stage.move(*HOME)
        stage.node('a', '-f')
    return way


def swipe(stage):
    stage.move(*stage.at('a'))
    for step in ('begin', 'update', 'end'):
        stage.fake('swipe', step)
    stage.move(*HOME)


def touch(stage):
    stage.fake('panel HEADLESS-1')
    stage.fake('touch down', 0, 10 / 1280, 10 / 720)
    stage.fake('touch motion', 0, 20 / 1280, 10 / 720)
    stage.fake('touch up', 0)


def pen(stage):
    for step in ('in', 'down', 'up', 'out'):
        stage.fake('pen', step, 10 / stage.width, 10 / stage.height)


def focus(stage):
    stage.node('x', '-f')
    stage.node('a', '-f')


def grab(stage):
    """An X11 menu grabs all of X11."""
    stage.node('x', '-f')
    stage.settle()
    stage.named['x']('grab', 'x')
    stage.key(KEY_A)
    stage.settle()
    stage.named['x']('ungrab', 'x')
    stage.node('a', '-f')


def window(stage):
    stage.named['new']('open', 'new')
    yield 'HEADLESS-1'
    stage.named['new']('close', 'new')


def bar(stage):
    stage.named['new']('layer', 'bar', 'overlay', '0', 'exclusive')
    yield 'HEADLESS-1'
    stage.named['new']('close', 'bar')


def monitor(stage):
    """A third monitor comes, gets a window and goes again. The window is then on a hidden workspace of the first one."""
    stage.signal(signal.SIGUSR2)
    stage.ipc('monitor', 'HEADLESS-3', '-f')
    stage.named['new']('open', 'new')
    yield 'HEADLESS-3'
    stage.signal(signal.SIGHUP)
    stage.named['new']('close', 'new')
    stage.ipc('monitor', 'HEADLESS-1', '-f')
    stage.move(*HOME)


def shape(stage):
    for monitor, change, back in (('HEADLESS-1', ('--scale', '2'), ('--scale', '1')),
                                 ('HEADLESS-1', ('--transform', '270'), ('--transform', 'normal')),
                                 ('HEADLESS-2', ('--enabled', 'false'), ('--enabled', 'true'))):
        for step in (change, back):
            stage.ipc('monitor', monitor, *step)
            yield 'HEADLESS-1'
    stage.move(*HOME)


NEW = 'mapped; focus; closed'
# The way in, what each client gets on the open session, and what it gets under a lock. None: not asked.
WAYS = {
    'a key': (lambda stage: stage.key(KEY_A), {'a': 'key 30 1; key 30 0'}, {}),
    'a binding': (lambda stage: stage.key(KEY_B), {}, {}),
    'a click': (click('a'), {'a': 'enter 10 10; press; release; leave'}, {}),
    'a click on X11': (click('x'), {'a': 'unfocus; focus', 'x': 'focus; press 10 10; release 10 10; unfocus'}, {}),
    'the focus': (focus, {'a': 'unfocus; focus', 'x': 'focus; unfocus'}, {}),
    'an X11 grab': (grab, {'a': 'unfocus; focus', 'x': 'focus; key 30 1; key 30 0; unfocus'}, {}),
    'a new window': (window, {'a': 'unfocus; focus', 'new': NEW}, {'new': 'mapped; closed'}),
    'a new layer': (bar, {'a': 'unfocus; focus', 'new': 'mapped bar; focus bar; closed bar'},
                    {'new': 'mapped bar; closed bar'}),
    'a new monitor': (monitor, {'a': 'unfocus; focus', 'new': 'mapped; focus; unfocus; closed'}, {'new': 'mapped; closed'}),
    'a new shape': (shape, None, {}),
}
if FAKES:
    WAYS |= {
        'touch': (touch, {'a': 'down 0 10 10; slide 0 20 10; up 0'}, {}),
        'a pen': (pen, {'a': 'pen-in; pen-motion 10 10; pen-motion 10 10; pen-down; pen-motion 10 10; pen-up; pen-out'}, {}),
        'a swipe': (swipe, {'a': 'enter 10 10; swipe 3; swipe-by 2.5 -1; swipe-end; leave'}, {}),
    }


def see(stage, what, monitor, color):
    """The client draws again after a new size: the picture comes with a later frame."""
    stage.until(lambda: stage.look(monitor, *AREA) == color, f'{monitor} to be {color}: {what}')


def try_all(stage, state, color):
    """color: of each monitor at rest, or None on the open session."""
    stage.opened = color is None
    for name, (way, opened, locked) in WAYS.items():
        what = f'{name}, {state}'
        for shown in way(stage) or ():
            seen = stage.look(shown, *AREA)
            if color is None:
                see(stage, what, shown, WINDOW)
            else:
                assert seen in (LOCK, BLACK), f'{what}: {shown} is {seen}'
        want = opened if color is None else locked
        if want is not None:
            stage.expect(what, **want)
        else:
            stage.forget()
        for shown in ('HEADLESS-1', 'HEADLESS-2') if color else ():
            see(stage, what, shown, color)
    if color is not None:
        try:
            stage.ipc('overview', 'open')
        except Failed as error:
            assert 'session is locked' in str(error), error
        else:
            raise AssertionError(f'the overview opens, {state}')


def new_locker(stage):
    locker = stage.client()
    locker('listen', 'keyboard')
    locker('lock')
    return locker


def lock(stage):
    """The lock counts as soon as no monitor shows a window, which can be before the lock program has the keyboard."""
    locker = new_locker(stage)
    stage.wait(lambda: locker.take('locked'), 'the lock')
    stage.wait(lambda: locker.take('focus HEADLESS-1'), 'the keyboard of the lock program')
    stage.forget()
    return locker


def lock_in_a_hold(stage):
    """A press, a finger, a pen and a capture on the window end with the lock, and do not come back."""
    stage.move(*stage.at('a'))
    stage.press()
    want = {'a': 'enter 10 10; press; leave; unfocus; suspended'}
    if FAKES:
        stage.fake('touch down', 0, 10 / 1280, 10 / 720)
        stage.fake('pen in', 10 / stage.width, 10 / stage.height)
        want['a'] = want['a'].replace('leave', 'down 0 10 10; pen-in; pen-motion 10 10; touch-cancel; pen-out; leave')
    recorder = stage.client()
    recorder('capture', 'a')
    stage.refuse('HEADLESS-2')
    locker = new_locker(stage)
    see(stage, 'the lock', 'HEADLESS-1', LOCK)
    if FAKES:
        locker('sync')
        assert 'locked' not in locker.events, 'locked, and one monitor still shows the windows'
    stage.refuse()
    stage.wait(lambda: locker.take('locked'), 'the lock')
    stage.wait(lambda: recorder.take('capture-stopped a'), 'the end of the capture')
    stage.release()
    if FAKES:
        stage.fake('touch up', 0)
        stage.fake('pen out', 0, 0)
    stage.expect('a hold when the lock comes', **want)
    second = new_locker(stage)
    stage.wait(lambda: second.take('lock-finished'), 'the answer to a second lock client')
    second.kill()
    stage.move(*HOME)
    return locker


def focus_after(stage):
    """The unlock gives the keyboard back to a floating window, and never to a hidden one."""
    stage.node('x', '-f')
    for hidden in (False, True):
        if hidden:
            stage.node('a', '-f', '-g', 'minimized=on')
        assert stage.windows()['x']['focused'], stage.windows()
        locker = lock(stage)
        stage.node('a', '-f')  # under a lock it changes nothing
        locker('unlock')
        locker.kill()
        windows = stage.windows()
        assert windows['x']['focused'] and windows['a']['visible'] != hidden, windows
    stage.node('a', '-f')  # who asks for it sees it
    a = stage.windows()['a']
    assert a['focused'] and a['visible'], a



# With a and b on the first monitor, c on the second and the focus on a: the steps, who has the focus then, and the way back
CHANGES = [
    ('nothing', '', 'a', ''),
    ('it floats', 'node a -t floating', 'a', 'node a -t tiled'),
    ('the other one floats', 'node b -t floating', 'a', 'node b -t tiled'),
    ('it hides', 'node a -g minimized=on', 'b', 'node a -g minimized=off'),
    ('it goes to the other monitor', 'node a -m HEADLESS-2', 'b', 'node a -m HEADLESS-1'),
    ('its workspace changes places', 'ipc subspace HEADLESS-1/home -s HEADLESS-2/side', 'a', 'ipc subspace HEADLESS-1/home -s HEADLESS-2/side'),
    ('the other monitor gets the focus', 'ipc monitor HEADLESS-2 -f', 'c', ''),
    ('it moves over the edge', 'node a -t floating; node a -v 1280 0', 'a', 'node a -v -1280 0; node a -t tiled'),
    ('its monitor goes and comes back', 'ipc monitor HEADLESS-1 --enabled false; ipc monitor HEADLESS-1 --enabled true', 'c', ''),
    ('a floating window opens', 'new: open float', 'float', 'new: close float'),
]


def focus_behind():
    """What a command does to the focus is the same on an open session and behind the lock."""
    with Stage('workspace("home", {"HEADLESS-1", "any"}) workspace("side", {"HEADLESS-2", "any"})\n'
               'rule("float", {state = "floating"})') as stage:
        for name, monitor in (('c', 2), ('b', 1), ('a', 1)):
            stage.do(f'ipc monitor HEADLESS-{monitor} -f')
            stage.start(name)('open', name)
        stage.start('new')
        wrong = []
        for what, steps, want, back in CHANGES:
            for locked in (False, True):
                stage.do('node a -f')
                locker = lock(stage) if locked else None
                stage.do(steps)
                if locked:
                    locker('unlock')
                    locker.kill()
                if (got := stage.focused()) != want:
                    wrong.append(f'{what}, {"behind the lock" if locked else "open"}: {got} has the focus, not {want}')
                stage.do(back)
        assert not wrong, '\n' + '\n'.join(wrong)


def marked():
    """Under a lock only the binds run that say so, each as on the open session. The lock program gets every other key."""
    count = 'function() n = (n or 0) + 1; shale.run("config", "outer_gap", n) end'
    f5, f6, f7, f8, f9, f10 = range(63, 69)
    with Stage('\n'.join(f'bind("{keys}", {count}, {{{options}}})' for keys, options in (
            ('F5', 'while_locked = true'), ('F6', ''), ('shift+F7', 'while_locked = true'), ('~F8', 'while_locked = true'),
            ('@F9', 'while_locked = true'), ('F10', 'while_locked = true, repeat_delay_ms = 30, repeat_interval_ms = 30'),
            ('F11;F5', '')))) as stage:
        stage.open('a')

        def total():
            return int(stage.ipc('config', 'outer_gap'))

        def tap(code):
            before = total()
            stage.key(code)
            return total() - before
        assert [tap(code) for code in (f5, f6, f8, f9)] == [1, 1, 1, 1]
        locker = lock(stage)
        for state in 'locked', 'the lock program is gone', 'locked again':
            stage.forget()
            assert [tap(code) for code in (f5, f8, f9)] == [1, 1, 1], state
            assert [tap(code) for code in (f6, f7, KEY_A)] == [0, 0, 0], f'{state}: a bind without the mark runs'
            assert [tap(code) for code in (87, f5)] == [0, 1], f'{state}: a chain'
            stage.hand('modifiers', '1')
            assert tap(f7) == 1, state
            stage.hand('modifiers', '0')
            before = total()
            stage.hand('key', str(f10), '1')
            stage.wait(lambda: total() > before + 2, 'the repeat')  # noqa: B023
            stage.hand('key', str(f10), '0')
            before = total()
            time.sleep(0.1)
            assert total() == before, f'{state}: the repeat goes on'
            stage.expect(state, a='')
            if state == 'the lock program is gone':
                locker = lock(stage)
                continue
            locker('sync')
            got = [event for event in locker.events if event.startswith('key')]
            want = [f'key HEADLESS-1 {code} {down}' for code in (f8, f6, f7, KEY_A, 87) for down in (1, 0)]
            assert got == want, f'{state}: the lock program got {got}'
            if state == 'locked':
                locker.kill()
                stage.wait(lambda: stage.state().session['lock_program'] == 'gone', 'the end of the lock program')
        locker('unlock')
        locker.kill()


def asleep():
    """The monitors go to sleep before the frame with the cover shows, as with `swaylock & wlopm --off`: then no window shows
    either."""
    with Stage('config("idle.power_fade_ms", 0)', FAKE_SESSION='1') as stage:
        stage.open('a')
        stage.move(*HOME)
        wire = Wire(stage)
        for step in ('bind m zwlr_output_power_manager_v1', 'bind o wl_output', 'bind r wl_output 1', 'm.get_output_power p o',
                     'm.get_output_power q r', 'expect q.mode 1'):
            wire(*step.split(' '))
        stage.refuse('HEADLESS-1')
        locker = new_locker(stage)
        for power in 'pq':
            wire(f'{power}.set_mode', '0')
            wire('expect', f'{power}.mode', '0')
        stage.wait(lambda: locker.take('locked'), 'the lock while the monitors sleep')
        stage.refuse()
        for power in 'pq':
            wire(f'{power}.set_mode', '1')
            wire('expect', f'{power}.mode', '1')
        for monitor in ('HEADLESS-1', 'HEADLESS-2'):
            see(stage, 'the lock after the sleep', monitor, LOCK)
        locker('unlock')
        locker.kill()
        see(stage, 'the open session', 'HEADLESS-1', WINDOW)
        # Another console is on the monitors: no frame reaches them, and no window shows there
        stage.fake('session off')
        stage.refuse('HEADLESS-1')
        locker = new_locker(stage)
        stage.wait(lambda: locker.take('locked'), 'the lock behind another console')
        stage.refuse()
        stage.fake('session on')
        for on in '01':  # the way back makes the monitors anew, which this session does not
            wire('p.set_mode', on)
            wire('expect', 'p.mode', on)
        assert (seen := stage.look('HEADLESS-1', *AREA)) in (LOCK, BLACK), f'{seen} after the way back'


def ends_of(stage, monitor, least=12):
    """How many pixels of the last row and column on the glass are so red, as only the window is."""
    path, *numbers = (stage.path/monitor).read_text().split()
    offset, stride, width, height = map(int, numbers)
    try:
        assert 'wlroots' in os.readlink(path)  # else the buffer is gone, and its number belongs to another one
        with open(path, 'rb') as memory:
            pixels = os.pread(memory.fileno(), stride * height, offset)
    except (OSError, AssertionError):
        return 0
    places = [(height - 1) * stride + x * 4 for x in range(width)] + [y * stride + (width - 1) * 4 for y in range(height)]
    return sum(pixels[at + 2] > pixels[at + 1] + least for at in places)


class Glass(Stage):
    def __init__(self, config, **env):
        super().__init__(config, **env)
        self.watch_glass()


def edge():
    """A monitor whose scale does not divide it ends in the middle of a logical pixel. No window shows there under the lock, also
    not while a window with a live blur moves over it."""
    monitor, wrong = 'HEADLESS-1', []

    with Glass('config{["animation.profile"] = "default", ["blur.enabled"] = true, border_width = 0, outer_gap = 0}\n'
               'rule("c", {opacity = 0.3, blur = true, blur_xray = false, state = "floating"})') as stage:
        stage.x11_display()
        stage.ipc('monitor', monitor, '-f')
        x = stage.open('x', program='X11_TEST_CLIENT_BIN')
        x('color', 'x', 'ff0000')
        stage.open('c')
        stage.start('new')

        def watch(what, *command):
            """The most that shows while a command under the lock is at work."""
            stage.ipc(*command) if command[0] == 'monitor' else stage.named['new'](*command)
            most, end = 0, time.monotonic() + .4
            while time.monotonic() < end:
                most = max(most, ends_of(stage, monitor))
            if most:
                wrong.append(f'{what}: {most} pixels')
        for scale in '1.25', '1.5', '1.75':
            for turn in 'normal', '90':
                stage.ipc('monitor', monitor, '--scale', '1', '--transform', turn)
                stage.settle()
                box = next(m['box'] for m in stage.state().monitors.values() if m['connector'] == monitor)
                c = stage.windows()['c']['box']
                stage.node('c', '-v', *(str(box[at] + box[size] - c[at] - c[size]) for at, size in (('x', 'width'), ('y', 'height'))))
                stage.until(lambda: ends_of(stage, monitor), 'the window at the edge of the open session')
                locker = lock(stage)
                watch(f'scale {scale}, {turn}', 'monitor', monitor, '--scale', scale)
                watch(f'a window opens at scale {scale}, {turn}', 'open', 'new')
                watch(f'a window closes at scale {scale}, {turn}', 'close', 'new')
                locker('unlock')
                locker.kill()
    assert not wrong, '\n'.join(['the window shows under the lock', *wrong])


def dims():
    """What darkens all monitors reaches over the last pixel too: no line of a window stays bright there."""
    def idle(stage):
        """Not in the config from the start: a slow client opens after the dim."""
        with open(stage.path/'config/shale/init.lua', 'a') as config:
            config.write('\nidle({{timeout_ms = 1, action = "dim"}})\n')
        stage.signal(signal.SIGUSR1)

    for what, start in (('the idle time', idle), ('the switch row', lambda stage: stage.ipc('overview', 'open', '--style', 'switcher'))):
        with Glass('config{["animation.profile"] = "none", border_width = 0, ["idle.dim_color"] = "#00000080", '
                   '["idle.fade_ms"] = 0, ["overview.dim_color"] = "#00000080"}', WLR_HEADLESS_OUTPUTS='1') as stage:
            stage.x11_display()
            stage.ipc('monitor', 'HEADLESS-1', '--scale', '1.75')
            stage.open('x', program='X11_TEST_CLIENT_BIN', fixed=True)('color', 'x', 'ff0000')
            stage.measure()
            left, top = stage.at('x', 0, 0)
            stage.node('x', '-v', str(731 - 100 - left), str(411 - 100 - top))
            stage.until(lambda: ends_of(stage, 'HEADLESS-1', 200), f'the window at the edge, before {what}')
            start(stage)
            stage.until(lambda: not ends_of(stage, 'HEADLESS-1', 200),
                        lambda: f'{what}: {ends_of(stage, "HEADLESS-1", 200)} bright pixels at the edge')


def fade():
    """The black that comes before a monitor is off reaches over its last pixel, and not over the monitor beside it."""
    left, right = 'HEADLESS-1', 'HEADLESS-2'
    with Stage('config{["animation.profile"] = "none", border_width = 0}') as stage:
        stage.x11_display()
        wire = Wire(stage)
        for step in 'bind m zwlr_output_power_manager_v1', 'bind o wl_output', 'm.get_output_power p o':
            wire(*step.split(' '))
        stage.ipc('monitor', left, '-f')
        stage.open('x', program='X11_TEST_CLIENT_BIN', fixed=True)('color', 'x', 'ff0000')

        def power(mode, fade_ms):
            stage.ipc('config', 'idle.power_fade_ms', str(fade_ms))
            wire('p.set_mode', mode)

        def corner():
            """The last ten columns and rows of the left monitor: one color, or 'mixed'. In a picture: shale draws each frame into the
            same memory, so a look there can find half of one."""
            return stage.look(left, 1270, 710, 10, 10)

        def beside():
            return stage.look(right, 0, box['height'] - 30, 1, 1)
        for scale in '1.1', '1.75', '2.25':
            stage.ipc('monitor', left, '--scale', scale)
            stage.measure()
            box = next(m['box'] for m in stage.state().monitors.values() if m['connector'] == left)
            x, y = stage.at('x', 0, 0)
            stage.node('x', '-v', str(box['x'] + box['width'] - 60 - x), str(box['y'] + box['height'] - 60 - y))
            stage.until(lambda: corner() == beside() == RED, lambda: f'the window over the edge at scale {scale}: {corner()}, {beside()}')
            power('0', 10000)
            stage.until(lambda: stage.look(left, 1260, 700, 8, 8) < 'd00000', 'the fade')
            assert corner() != 'mixed', f'scale {scale}: in the fade the last column and row have another color than the rest'
            assert beside() == RED, f'scale {scale}: {beside()} beside a monitor that fades'
            power('1', 0)
            power('0', 0)
            wire('expect', 'p.mode', '0')
            assert beside() == RED, f'scale {scale}: {beside()} beside a monitor that is off'
            power('1', 0)
            wire('expect', 'p.mode', '1')
            stage.until(lambda: corner() == RED, 'the window after the monitor is on again')


def main():
    with Stage() as stage:
        # Not in Lua: that runs /bin/sh, which cannot load the shims of the stage where it is not of Nix (CI)
        stage.ipc('wm', '--bind', 'b', '--', 'sh', '-c', 'echo >$BOUND')
        stage.x11_display()
        stage.move(*HOME)
        stage.ipc('monitor', 'HEADLESS-1', '-f')
        stage.open('x', program='X11_TEST_CLIENT_BIN', fixed=True)
        stage.open('a', 'keyboard', 'pointer', 'gestures', 'touch', 'pen', 'states')
        stage.start('new', 'keyboard')
        stage.forget()
        try_all(stage, 'open', None)
        locker = lock_in_a_hold(stage)
        try_all(stage, 'locked', LOCK)
        assert 'key HEADLESS-1 30 1' in locker.events, locker.events
        locker.kill()
        try_all(stage, 'the lock client died', BLACK)
        locker = lock(stage)
        try_all(stage, 'a new lock client', LOCK)
        stage.move(*stage.at('a'))
        locker('unlock')
        locker.kill()
        stage.expect('the unlock, and no motion after it', a='focus; resumed; enter 10 10')
        stage.move(*HOME)
        stage.forget()
        try_all(stage, 'open again', None)
        stage.wait(lambda: len(stage.bound) >= 2, 'the command of the binding')
        assert len(stage.bound) == 2, f'the binding ran {len(stage.bound)} times on two open sessions'
        focus_after(stage)
        lock(stage)  # and shale ends while it is locked
    focus_behind()
    asleep()
    marked()


# All that a pen and its pad can do, at 128 72 and 256 72, and what a client hears of it
PEN_IN = 'fake pen in .1 .1; fake pad attach; fake pen down .1 .1; fake pen button 331 1'
PEN_OUT = ('fake pen axes; fake pen move .2 .1; fake pad ring; fake pad button 0 1; fake pad button 0 0; fake pen button 331 0; '
           'fake pen up .2 .1; fake pen out 0 0')
COMES = 'pen-in; pad-in; pen-motion 128 72'
AXES = 'pressure 49151; distance 16383; tilt 12 -3; rotation 45; slider 32767; wheel 15 0; '
GOES = 'pen-motion 256 72; pad-ring 45; pad-button 0 1; pad-button 0 0; pen-button 331 0; pen-motion 256 72; '
ALL = (f'{COMES}; pen-motion 128 72; pad-out; pad-in; pen-motion 128 72; pen-down; pen-button 331 1; {AXES}{GOES}pen-up; pen-out; pad-out')
CLICKS = 'press; press 273; motion 256 72; release 273; release'
# What the lock client binds: what it hears of a pen that was down before the lock, of all of it at first, and later
LOCKERS = {'pen': (f'pen-in; pad-in; {GOES}pen-out; pad-out', ALL, ALL),
           'pointer': ('enter 256 72', f'motion 128 72; {CLICKS}', f'enter 128 72; {CLICKS}')}


def pen_lock():
    """While the session is locked a pen and its pad reach the lock alone, whether it knows a pen or not, and wake the session."""
    for known, (late, first, later) in LOCKERS.items():
        with Stage(WLR_HEADLESS_OUTPUTS='1') as stage:
            stage.open('a', 'pointer', 'pen')
            wire = Wire(stage)
            for step in ('bind s wl_seat', 'bind n ext_idle_notifier_v1', 'n.get_idle_notification i 100 s'):
                wire(*step.split(' '))

            def check(what, **want):
                stage.expect(f'{what}, and a lock that knows a {known}', **want)  # noqa: B023

            def use_pen(what, **want):
                """Its first motion wakes the session."""
                wire('expect', 'i.idled')  # noqa: B023
                stage.do('fake pen move .1 .1')  # noqa: B023
                wire('expect', 'i.resumed')  # noqa: B023
                stage.do(f'{PEN_IN}; {PEN_OUT}')  # noqa: B023
                check(what, **want)

            def start_lock():
                """Its surface has the name of the monitor."""
                locker = stage.start('HEADLESS-1', 'pointer', known)  # noqa: B023
                locker('lock')
                stage.wait(lambda: locker.take('locked'), 'the lock')  # noqa: B023
                stage.settle()  # it can say so before it sends its surface
                return locker

            stage.move(128, 72)
            stage.forget()
            stage.do(PEN_IN)
            locker = start_lock()
            stage.do(PEN_OUT)
            check('a pen that is down when the lock starts', **{'HEADLESS-1': late}, a=f'pen-in; pen-motion 128 72; pad-in; '
                  'pen-motion 128 72; pen-down; pen-button 331 1; pen-up; pen-button 331 0; pen-out; pad-out; leave')
            use_pen('locked', **{'HEADLESS-1': first})
            stage.do(PEN_IN)
            stage.named.pop('HEADLESS-1').kill()
            use_pen('the lock client died with the pen down')
            locker = start_lock()
            use_pen('a new lock client', **{'HEADLESS-1': later})
            stage.do(PEN_IN)
            stage.settle()
            locker('unlock')
            stage.named.pop('HEADLESS-1')
            stage.do(PEN_OUT)
            check('the unlock with the pen down', a=f'enter 128 72; pen-in; pad-in; {GOES}pen-out; pad-out')
            use_pen('open again', a=ALL)


{'edge': edge, 'dims': dims, 'fade': fade, 'pen': pen_lock}[sys.argv[1]]() if sys.argv[1:] else main()
