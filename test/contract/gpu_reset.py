#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A reset of the GPU takes the renderer with all textures: shale makes a new one, and each monitor looks as before."""
import os
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import Stage  # noqa: E402
from wire import Wire  # noqa: E402

LEFT, RIGHT = 'HEADLESS-1', 'HEADLESS-2'
CONFIG = '''config{["animation.profile"] = "none", border_width = 6, outer_gap = 20, ["corner.radius"] = 12, ["zoom.max"] = 8, ["idle.power_fade_ms"] = 0,
       ["shadow.enabled"] = true, ["blur.enabled"] = true, ["blur.noise"] = 0, ["opacity.default"] = 0.8}
rule("top", {state = "floating", size = "400x300", position = "300,200", blur = true})
rule("float", {state = "floating", size = "300x211", position = "31,401"})
'''


class Card(Stage):
    def __init__(self):
        super().__init__(CONFIG)
        self.env['LD_PRELOAD'] += ':' + os.environ['MONITOR_MEMORY_SO'] + ':' + os.environ['GPU_RESET_SO']
        self.env['MONITOR_MEMORY'] = str(self.path)
        self.env['GPU_RESET'] = str(self.path/'reset')
        self.env['WLR_SCENE_DISABLE_DIRECT_SCANOUT'] = '1'  # the memory of a client goes with its buffer
        self.resets = 0

    def keep(self, name):
        """A window whose client keeps its buffers."""
        self.start(name)('keep')
        self.named[name]('open', name)
        self.wait(lambda: name in self.windows(), f'the window {name}')

    def reset(self, refusals=0):
        """The next pass finds the context lost; something has to draw."""
        Path(self.env['GPU_RESET']).write_text(str(refusals))
        self.resets += 1

    def back(self):
        self.until(lambda: self.log.read_text().count('GPU reset: renderer recreated') == self.resets, 'the new renderer')
        self.still()

    def glass(self, monitor):
        """All of what the monitor shows."""
        path, *numbers = (self.path/monitor).read_text().split()
        offset, stride, _, height = map(int, numbers)
        try:
            with open(path, 'rb') as memory:
                return os.pread(memory.fileno(), stride * height, offset)
        except OSError:  # a new renderer freed this buffer, and its number can be a socket now
            return b''

    def same(self, before, what):
        def differ(monitor):
            now, then = self.glass(monitor), before[monitor]
            places = [i // 4 for i in range(0, len(then), 4) if now[i:i + 3] != then[i:i + 3]]
            rows, columns = [n // 1280 for n in places], [n % 1280 for n in places]
            return places and f'{len(places)} pixels from {min(columns)}, {min(rows)} to {max(columns)}, {max(rows)}'
        for monitor, picture in before.items():
            self.until(lambda: self.glass(monitor) == picture, lambda: f'{monitor} to be as before {what}: {differ(monitor)} differ')

    def both(self):
        self.still()
        return {monitor: self.glass(monitor) for monitor in (LEFT, RIGHT)}


def windows(stage):
    """Tiles, a glass window over them, an X11 window, a bar and the cursor, on two monitors."""
    for name in ('a', 'b', 'top'):
        stage.keep(name)
    stage.x11_display()
    stage.open('x', program='X11_TEST_CLIENT_BIN')
    stage.ipc('monitor', RIGHT, '-f')
    stage.keep('c')
    stage.do('a: blink a; a: blink a; a: blink a')  # more than one buffer
    stage.move(500, 300)
    before = stage.both()
    for refusals in (0, 0, 2):
        stage.reset(refusals)
        stage.do('c: draw c')
        stage.back()
        stage.same(before, f'the reset with {refusals} refusals')
    assert '(attempt 1)' in stage.log.read_text(), 'nothing in the log about the refusals'
    # A window draws, opens, moves and closes as always, and the blur below the glass one is new
    stage.do('a: blink a')
    changed = stage.both()
    assert changed[LEFT] != before[LEFT]
    stage.do('a: blink a')
    stage.same(before, 'the new frames')


def states(stage):
    """In the zoom, a mirror and the lock, and with the overview, which ends."""
    stage.move(500, 300)
    stage.ipc('monitor', LEFT, '--zoom', '2')
    before = stage.both()
    stage.reset()
    stage.do('c: draw c')
    stage.back()
    stage.same(before, 'the reset in the zoom')
    stage.ipc('monitor', LEFT, '--zoom', 'off')
    before = stage.both()
    stage.ipc('overview', 'open')
    stage.reset()
    stage.do('c: draw c')
    stage.back()
    stage.same(before, 'the reset in the overview')
    stage.ipc('monitor', RIGHT, '--mirror', LEFT)
    before = stage.both()
    stage.reset()
    stage.do('top: draw top')
    stage.back()
    stage.same(before, 'the reset of a mirror')
    stage.ipc('monitor', RIGHT, '--mirror', 'off')
    unlocked = stage.both()
    locker = stage.client()
    locker('keep')
    locker('lock')
    stage.wait(lambda: locker.take('locked'), 'the lock')
    before = stage.both()
    stage.reset()
    stage.move(400, 300)
    stage.move(500, 300)
    stage.back()
    stage.same(before, 'the reset behind the lock')
    locker('unlock')
    locker.kill()
    stage.same(unlocked, 'the lock')


def in_between(stage):
    """What happens while there is no renderer: a window closes, one opens, one draws, a monitor goes."""
    stage.reset(3)
    stage.do('a: draw a')
    # Commands, which check the model, right after a refusal too
    stage.until(lambda: stage.query('--perf') and '(attempt 2)' in stage.log.read_text(), 'the second refusal')
    stage.do('b: close b')
    stage.keep('d')
    stage.do('a: blink a')
    stage.back()
    after = stage.both()
    # The same without a reset
    for name in ('d', 'a'):
        stage.do(f'{name}: draw {name}')
    stage.do('a: blink a')
    stage.same(after, 'the windows that changed while there was no renderer')
    # All monitors sleep when the new renderer comes
    wire = Wire(stage)
    for step in ('bind m zwlr_output_power_manager_v1', 'bind o wl_output', 'bind r wl_output 1', 'm.get_output_power p o',
                 'm.get_output_power q r', 'expect q.mode 1'):
        wire(*step.split(' '))

    def power(mode):
        for monitor in 'pq':
            wire(f'{monitor}.set_mode', mode)
            wire('expect', f'{monitor}.mode', mode)
    stage.do('a: draw a')
    before = stage.both()
    refusals = stage.log.read_text().count('(attempt 1)')
    stage.reset(1)
    stage.do('a: draw a')
    stage.until(lambda: stage.log.read_text().count('(attempt 1)') > refusals, 'the refusal')
    power('0')
    stage.back()
    power('1')
    stage.same(before, 'the reset while the monitors sleep')


def dark(stage):
    """A monitor that should light up and cannot, for the GPU was reset while it was dark, or the kernel refuses: it does so with
    the new renderer, and else with a later input."""
    wire = Wire(stage)
    for step in ('bind m zwlr_output_power_manager_v1', 'bind o wl_output', 'bind r wl_output 1', 'm.get_output_power p o', 'm.get_output_power q r'):
        wire(*step.split(' '))
    config = stage.path/'config/shale/init.lua'
    text = config.read_text()

    def idle(action):
        """A new idle time counts as an input."""
        config.write_text(text + (f'\nidle({{{{timeout_ms = 1, action = "{action}"}}}})\n' if action else ''))
        stage.signal(signal.SIGUSR1)

    def power(mode):
        for monitor in 'pq':
            wire(f'{monitor}.set_mode', mode)
        wire.sync()

    def lit(want, what):
        def on():
            return [m['awake'] for m in sorted(stage.state().monitors.values(), key=lambda m: m['connector']) if m['in_use']]
        stage.until(lambda: on() == want, lambda: f'the monitors to be {want}, not {on()}: {what}')

    stage.move(500, 300)
    before = stage.both()
    for what, off, on in (('a power client', lambda: power('0'), lambda: power('1')), ('the idle time', lambda: idle('off'), lambda: idle(''))):
        off()
        lit([False, False], what)
        stage.reset(1)
        on()
        lit([True, True], f'{what} after a reset')
        stage.back()
        stage.same(before, f'a reset in the dark and {what}')
    # The user sleeps on: a monitor that failed does not light up by itself, only with the next input
    idle('off')
    lit([False, False], 'the idle time')
    stage.refuse(LEFT)
    idle('')
    lit([False, True], 'the left monitor refuses')
    for x in 510, 520:
        stage.move(x, 300)
    lit([False, True], 'it refuses still')
    stage.refuse()
    lit([False, True], 'no input')
    time.sleep(.6)  # it tries twice a second at most
    stage.move(530, 300)
    lit([True, True], 'an input after it works again')
    # The idle time comes again while one refuses: it stays dark with the others, and an input wakes all of them
    idle('off')
    lit([False, False], 'the idle time again')
    stage.refuse(LEFT)
    idle('')
    lit([False, True], 'the left monitor refuses again')
    stage.reset(5)
    stage.move(550, 300)
    stage.do('c: draw c')  # on the right monitor: the left one draws nothing
    stage.until(lambda: stage.log.read_text().count('GPU reset: no new renderer yet (attempt 1)') > 2, 'a reset')
    idle('off')
    lit([False, False], 'the idle time while it refuses')
    stage.refuse()
    stage.back()
    lit([False, False], 'the new renderer wakes no monitor that the idle time turned off')
    idle('')
    lit([True, True], 'an input after both')
    # Who turned it off in the meantime finds it off
    power('0')
    lit([False, False], 'off')
    stage.refuse(LEFT)
    power('1')
    lit([False, True], 'the left monitor refuses the power client')
    power('0')
    lit([False, False], 'off again')
    stage.refuse()
    time.sleep(.6)
    stage.move(540, 300)
    stage.settle()
    lit([False, False], 'an input after a power client turned them off')
    power('1')
    lit([True, True], 'on again')


def plug(stage):
    """A monitor that is plugged in while there is no renderer lights up with the new one, as if there had been no reset:
    its mode, scale, turn and place, its windows and its picture. One that the config disables stays dark."""
    third = 'HEADLESS-3'
    config = stage.path/'config/shale/init.lua'
    text = config.read_text()
    lit = stage.path/third  # with the first frame; no list has a monitor that the config disables
    Path(stage.env['GPU_RESET'] + '.modes').touch()

    def look():
        stage.still()
        # A mirror is no monitor, so --perf has it
        monitors = [m for m in stage.state().monitors.values() if m['connector'] == third]
        mirror = stage.query('--perf')['monitors'].get(third, {}).get('mirror_of')
        return ([{key: m[key] for key in ('awake', 'in_use', 'box', 'area', 'scale', 'transform', 'vrr')} for m in monitors], mirror,
                {name: (w['box'], w['visible'], w['kind']) for name, w in stage.windows().items()}, stage.glass(third) if lit.exists() else None)

    def told(want):
        now = look()
        return [(a, b) for a, b in zip(want[:3], now) if a != b] or 'another picture'

    def plugged(count):
        """One that is disabled is there too."""
        if count == 2:
            lit.unlink(missing_ok=True)
        stage.signal(signal.SIGUSR2 if count == 3 else signal.SIGHUP)
        stage.until(lambda: len([m for m in stage.query('--perf')['monitors'].values()]) == count, f'{count} monitors')

    def tried():
        return stage.log.read_text().count('GPU reset: no new renderer yet (attempt 1)')

    # The kernel refuses it: the next input tries again
    stage.refuse(third)
    plugged(3)
    assert not look()[0][0]['awake'] and not lit.exists(), 'it lights up although it is refused'
    stage.refuse()
    time.sleep(.6)  # it tries twice a second at most
    stage.move(500, 300)
    stage.until(lambda: look()[0][0]['awake'] and lit.exists(), 'the refused monitor to light up with an input')
    plugged(2)
    first = True
    for what, line in (('its first mode', ''), ('a line in the config', 'position = {2560, 0}, mode = "1600x900", scale = 1.25, transform = "90"'),
                       ('a line that disables it', 'enabled = false'), ('a mirror', None)):
        config.write_text(text + (f'\nmonitor("unknown:unknown:{third}", {{{line}}})\n' if line else ''))
        stage.signal(signal.SIGUSR1)
        plugged(3)
        if first:  # its windows leave with it and come back with it
            stage.ipc('monitor', third, '-f')
            for name in ('d', 'float'):
                stage.keep(name)
        first = False
        if line is None:
            stage.ipc('monitor', third, '--mirror', LEFT)
        plugged(2)
        plugged(3)
        want = look()
        assert lit.exists() == (line != 'enabled = false'), what
        plugged(2)
        stage.reset(2)
        refusals = tried()
        stage.do('a: draw a')
        stage.until(lambda: tried() > refusals, 'a refusal')
        plugged(3)
        assert stage.log.read_text().count('GPU reset: renderer recreated') < stage.resets, 'plugged in too late'
        stage.back()
        stage.until(lambda: look() == want, lambda: f'{third} with {what} to be as without a reset, and not: {told(want)}')
        plugged(2)


def no_buffer(stage):
    """Clients that destroyed their buffers, as Xwayland does after a second: they have to draw again."""
    paper = stage.start('paper')
    paper('listen', 'sizes')
    paper('layer', 'paper', 'background', '0')
    stage.open('e')
    stage.open('float')
    before, boxes = stage.both(), {name: window['box'] for name, window in stage.windows().items()}
    stage.reset()
    stage.do('c: draw c')
    stage.back()
    stage.same(before, 'the reset with windows that have no buffer')
    sizes = [event for event in paper.events if event.startswith('size ')]
    assert sizes == ['size paper 1280 720', 'size paper 1280 721', 'size paper 1280 720'], sizes
    assert boxes == {name: window['box'] for name, window in stage.windows().items()}
    # Fullscreen, which can be a game: it hears of no other size, so it is empty until it draws
    stage.do('float: listen sizes')
    stage.node('float', '-t', 'fullscreen')
    before = stage.both()
    sizes = [event for event in stage.named['float'].events if event.startswith('size ')]
    stage.reset()
    stage.do('a: draw a')
    stage.back()
    assert sizes == [event for event in stage.named['float'].events if event.startswith('size ')]
    empty = stage.both()
    assert empty[RIGHT] != before[RIGHT]
    stage.do('float: commit float')
    assert stage.both() == empty, 'a commit without a buffer'
    # Nothing of a private window that was above it stays
    stage.ipc('rule', '-a', 'secret', 'private=hide')
    stage.node('float', '-f')
    stage.keep('secret')
    stage.node('secret', '-t', 'floating')
    assert stage.both()[RIGHT] != empty[RIGHT], 'the private window does not show'
    stage.do('secret: close secret')
    stage.same(empty, 'the private window')
    stage.do('float: draw float')
    stage.until(lambda: stage.glass(RIGHT) == before[RIGHT], 'the fullscreen window')
    # The Overview opens with a card that has no picture, and gets it when the window draws
    paper('close', 'paper')  # it has the color of the windows
    before = stage.both()
    stage.reset()
    stage.do('a: draw a')
    stage.back()
    for mode in ('windows', 'workspaces', 'switcher'):
        stage.ipc('overview', 'open', '--style', mode)
        stage.ipc('overview', 'close')
    stage.ipc('overview', 'open')
    empty = stage.both()
    stage.do('float: draw float')
    stage.until(lambda: stage.glass(RIGHT) != empty[RIGHT], 'the picture on the card')
    stage.ipc('overview', 'close')
    stage.until(lambda: stage.glass(RIGHT) == before[RIGHT], 'the fullscreen window after the Overview')


def menus(stage):
    """The menu of a bar and the one of a window are asked to draw too, each time."""
    bar = stage.start('bar')
    bar('listen', 'sizes')
    bar('layer', 'bar', 'top', '30')
    stage.do('bar: popup menu bar 100 20 160 120')
    stage.open('e')
    stage.do('e: listen sizes; e: popup more e 50 60 200 90')
    before = stage.both()
    for what, refusals in (('one reset', [0]), ('two resets', [0, 0]), ('a reset with a refusal', [1])):
        for refusal in refusals:
            stage.reset(refusal)
            stage.do('c: draw c')
            stage.until(lambda: stage.log.read_text().count('GPU reset: renderer recreated') == stage.resets, 'the new renderer')
        stage.back()
        stage.same(before, f'{what} with open menus')
    sizes = [event for event in bar.events if event.startswith('size bar')]
    assert sizes == ['size bar 1280 30', *['size bar 1280 31', 'size bar 1280 30'] * 4], sizes
    sizes = [event for event in bar.events if event.startswith('size menu')]
    assert set(sizes) == {'size menu 160 120', 'size menu 160 121'} and sizes[-1] == 'size menu 160 120', sizes


def hidden(stage):
    """A client hides its menu or its window while shale asks it to draw, and keeps the surface: that one takes no size."""
    def sizes(client, name):
        client('sync')
        return [event for event in client.events if event.startswith(f'size {name} ')]

    bar = stage.start('bar')
    bar('listen', 'sizes')
    bar('layer', 'bar', 'top', '30')
    stage.open('e')
    stage.do('e: listen sizes; e: draw e')
    # Three times: on a busy machine shale can read too late that it is hidden
    for client, name, show in 3 * ((bar, 'menu', 'popup menu bar 100 20 160 120'), (stage.named['e'], 'e', 'open e')):
        client(*show.split())
        before, known = stage.both(), sizes(client, name)[-1]
        _, _, width, height = known.split()
        client('vanish', name)
        while bar.take('size bar 1280 30'):
            pass
        stage.reset()
        stage.do('c: draw c')
        stage.until(lambda: client.take(f'vanished {name} {width} {int(height) + 1}'), f'{name} to hide')
        stage.until(lambda: bar.take('size bar 1280 30'), 'the end of the time to draw')
        stage.back()
        client(*show.split())
        stage.same(before, f'{name} is open again')
        assert sizes(client, name)[-1] == known, sizes(client, name)
    # The window is hidden before the reset, and the subsurface in it still has its buffer
    stage.start('g')('open', 'g', 'gtk')
    stage.do('g: unmap g')
    stage.reset()
    stage.do('c: draw c')
    stage.back()
    # Before version 3 a popup gets one size only
    stage.env['OLD_XDG_SHELL'] = '1'
    stage.open('old')
    stage.do('old: listen sizes; old: popup list old 50 60 200 90')
    stage.reset()
    stage.do('c: draw c')
    stage.back()
    old = stage.named['old']
    assert len(sizes(old, 'old')) == 2 and len(sizes(old, 'list')) == 1, old.events


def lock(stage):
    """The desktop never shows behind a lock whose picture shale has not: its client destroys its buffers."""
    def hidden(what):
        """Places without the pointer: the locker or black."""
        for monitor in (LEFT, RIGHT):
            glass = stage.glass(monitor)
            seen = {glass[4 * (1280 * y + x):][:3].hex() for x in range(40, 1280, 200) for y in range(40, 720, 130)}
            assert seen <= {'000000', '404040'}, f'{what}: {monitor} shows {seen}'

    def locked(what):
        locker = stage.client()
        locker('listen', 'sizes')
        locker('lock')
        stage.wait(lambda: locker.take('locked'), f'the lock {what}')
        hidden(what)
        return locker

    def unlock(locker):
        locker('unlock')
        locker.kill()
        stage.same(desktop, 'the lock')

    stage.move(500, 300)
    desktop = stage.both()
    locker = locked('as always')
    picture = stage.both()
    stage.reset()
    stage.move(400, 300)
    stage.back()
    hidden('after a reset')
    stage.move(500, 300)
    stage.same(picture, 'the reset behind a lock without a buffer')
    sizes = [event for event in locker.events if event.startswith('size ')]
    assert sorted(sizes) == sorted(['size lock 1280 720'] * 4 + ['size lock 1280 721'] * 2) and sizes[-1].endswith('720'), sizes
    unlock(locker)

    stage.reset(2)
    stage.do('a: draw a')
    stage.do('a: blink a')
    locker = locked('without a renderer')
    stage.back()
    hidden('with the new renderer')
    stage.same(picture, 'the lock without a renderer')
    unlock(locker)

    # After the frame with the cover, and before the monitor shows it
    stage.resets += 1
    Path(stage.env['GPU_RESET'] + '.shown').write_text('1')
    locker = locked('that is lost with its frame')
    assert stage.log.read_text().count('GPU reset: renderer recreated') == stage.resets, 'locked without a renderer'
    stage.back()
    stage.same(picture, 'the lock that was lost with its frame')
    unlock(locker)

    # Without a reset: no buffer becomes a texture
    fails = Path(stage.env['GPU_RESET'] + '.import')
    fails.touch()
    locker = locked('whose buffer fails')
    stage.still()
    hidden('whose buffer fails')
    fails.unlink()
    unlock(locker)


with Card() as stage:
    if sys.argv[1] == 'windows':
        windows(stage)
    else:
        for name in ('a', 'b', 'top'):
            stage.keep(name)
        stage.ipc('monitor', RIGHT, '-f')
        stage.keep('c')
        stage.do('a: blink a')
        {'states': states, 'in_between': in_between, 'no_buffer': no_buffer, 'dark': dark, 'plug': plug, 'lock': lock, 'menus': menus, 'hidden': hidden}[sys.argv[1]](stage)
