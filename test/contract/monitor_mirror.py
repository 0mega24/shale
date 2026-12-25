#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A mirror leaves the layout and shows its source; it is never the primary monitor, and it stays one through a lock.
A monitor that is placed over another one mirrors that part. When it is a monitor again, or its source is
unplugged, each name, subspace and window is where it was. Turned monitors show the same picture, also in their mirrors;
what a mirror does with the zoom and with private windows is in zoom.py and private.py."""
import array
import os
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed  # noqa: E402
from stage import FAKES, Stage  # noqa: E402

LEFT, RIGHT = (f'monitor("unknown:unknown:HEADLESS-{i}", {{name = "%s"%s}}) ' for i in (1, 2))
NAMES = LEFT % ('left', '') + RIGHT % ('right', '')
SPACES = NAMES + 'workspace("own", {"HEADLESS-2", "any"}) workspace("guest", {"HEADLESS-1", "any"})'
MIRROR, ALONE = 'ipc monitor right --mirror left', 'ipc monitor HEADLESS-2 --mirror off'
OFF, ON = 'ipc monitor right --enabled false', 'ipc monitor HEADLESS-2 --enabled true'
IN_A_ROW = 'ipc monitor HEADLESS-3 --mirror off; ipc monitor HEADLESS-3 --scale 1 --position 3840,0; ipc monitor HEADLESS-2 --position 2560,0; ipc monitor left --scale 0.5 --position 0,0'
AWAY = (('--position 100,50', '--position 1280,0'), ('--enabled false', '--enabled true'))


def comes_back():
    """Its name finds a monitor that is a mirror or off, and it has its name, subspaces and windows again."""
    for monitors in ('"HEADLESS-2", "any"', '"HEADLESS-2"', '"HEADLESS-2", "HEADLESS-1"'):
        yield (f'subspaces for {monitors}', f'reload {LEFT % ("left", "")}{RIGHT % ("file", "")}workspace("base", {{"HEADLESS-1"}}) '
               f'workspace("one", {{{monitors}}}) workspace("two", {{{monitors}}})', None)
        for name in ('file', 'given'):
            for away, back in AWAY:
                yield (f'{name} after {away}, with {monitors}', f'ipc monitor HEADLESS-2 -n {name}; node a -w {name}/two; '
                       f'ipc monitor {name} {away}; gone; ipc monitor {name} {back}', f'*left@0,0 {name}@1280,0, a on {name}: one >two')


# The steps, then each monitor (* the primary one, = a mirror, ~ of a part) and the subspaces beside the window.
ROWS = [
    ('at the start', '', '*left@0,0 right@1280,0'),
    ('the primary one becomes a mirror', 'ipc monitor right --primary; ipc monitor right --mirror left; draws; one_output', '*left@0,0 HEADLESS-2=left'),
    ('a lock, and nothing changes behind it', 'count; hand: lock; draws; rests; hand: unlock', '*left@0,0 HEADLESS-2=left'),
    ('again, and it has a mirror itself', 'ipc monitor HEADLESS-2 --mirror left; refused left --mirror HEADLESS-2; draws', '*left@0,0 HEADLESS-2=left'),
    ('a monitor again', 'ipc monitor right --mirror off', 'left@0,0 *right@1280,0'),
    ('a mirror since the lock', 'forget; hand: lock; heard hand locked; ipc monitor right --mirror left; hand: unlock; draws', '*left@0,0 HEADLESS-2=left'),
    ('and a monitor under the lock', 'forget; hand: lock; heard hand locked; ipc monitor HEADLESS-2 --mirror off; hand: unlock', 'left@0,0 *right@1280,0'),
    ('by the setting', 'ipc monitor left --primary; config mirror.HEADLESS-2 primary', '*left@0,0 HEADLESS-2=left'),
    ('it follows another choice of the primary one', 'monitors SIGUSR2 3; ipc monitor HEADLESS-3 --primary',
     'left@0,0 HEADLESS-2=HEADLESS-3 *HEADLESS-3@1280,0'),
    ('a mirror of a mirror shows its source', 'ipc monitor left --mirror HEADLESS-2; refused HEADLESS-3 --mirror HEADLESS-1',
     'HEADLESS-1=HEADLESS-3 HEADLESS-2=HEADLESS-3 *HEADLESS-3@0,0'),
    ('it shows its own again', 'ipc monitor HEADLESS-1 --mirror off; ipc monitor HEADLESS-3 --position 1280,0; ipc monitor left --position 0,0', 'left@0,0 HEADLESS-2=HEADLESS-3 *HEADLESS-3@1280,0'),
    ('that one is off', 'ipc monitor HEADLESS-3 --enabled false', '*left@0,0 HEADLESS-2=left'),
    ('and on', 'ipc monitor HEADLESS-3 --enabled true', 'left@0,0 HEADLESS-2=HEADLESS-3 *HEADLESS-3@1280,0'),
    ('and unplugged', 'monitors SIGHUP 2', '*left@0,0 HEADLESS-2=left'),
    ('without it', 'config mirror.HEADLESS-2', '*left@0,0 right@1280,0'),
    ('by the file', f'reload {NAMES}config("mirror.HEADLESS-2", "HEADLESS-1")', '*left@0,0 HEADLESS-2=left'),
    ('not in the file any more', f'reload {NAMES}', '*left@0,0 right@1280,0'),
    ('over the other one', 'ipc monitor left --position 0,0; ipc monitor right --position 100,50; draws', '*left@0,0 HEADLESS-2~left@100,50'),
    # Rounding can put the part a hair beside the picture, where wlroots would stop
    ('over a turned one', 'ipc monitor right --position 1280,0 --scale 2; ipc monitor left --position 0,0 --scale 1.75 --transform 180; ipc monitor right --position 201,50; draws; '
     'ipc monitor right --position 1280,0 --scale 1; ipc monitor left --position 0,0 --scale 1 --transform normal', '*left@0,0 right@1280,0'),
    ('beside it', 'ipc monitor right --position 1280,0', '*left@0,0 right@1280,0'),
    ('of itself', 'refused left --mirror left', '*left@0,0 right@1280,0'),
    # Its settings do not make it a monitor again: that one would show the picture of the other
    ('a mirror with other settings', 'ipc monitor right --mirror left; ipc monitor HEADLESS-2 --mode 800x600 --scale 2 --position 3000,0; draws; '
     'ipc monitor HEADLESS-2 --mode 1280x720 --scale 1 --enabled true; draws', '*left@0,0 HEADLESS-2=left'),
    ('the source is off, and it has the place that it got', 'ipc monitor left --enabled false; refused HEADLESS-2 --enabled false', '*right@3000,0'),
    ('a mirror that is off is no mirror', 'ipc monitor left --enabled true; ipc monitor left --position 0,0; ipc monitor right --mirror left; '
     'ipc monitor HEADLESS-2 --enabled false; refused left --enabled false', '*left@0,0'),
    ('and a monitor when it is on', 'ipc monitor HEADLESS-2 --enabled true; ipc monitor right --position 1280,0', '*left@0,0 right@1280,0'),
    ('the source by the setting is off', 'config mirror.HEADLESS-2 HEADLESS-1; ipc monitor left --enabled false', '*right@1280,0'),
    ('and on', 'ipc monitor left --enabled true', '*left@0,0 HEADLESS-2=left'),
    ('without the setting', 'config mirror.HEADLESS-2; ipc monitor left --position 0,0; ipc monitor right --position 1280,0', '*left@0,0 right@1280,0'),
    # Out of the layout and back: to the chosen place, or to an automatic one
    *[(f'its place after {what}', f'ipc monitor right --position 0,720; {steps}', '*left@0,0 right@' + place) for what, steps, place in (
        ('a mirror', f'{MIRROR}; {ALONE}', '0,720'),
        ('the setting', 'config mirror.HEADLESS-2 left; config mirror.HEADLESS-2', '0,720'),
        ('off', f'{OFF}; {ON}', '0,720'),
        ('a mirror that was off', f'{MIRROR}; {OFF}; {ON}', '0,720'),
        ('a mirror that slept', f'{MIRROR}; ipc monitor HEADLESS-2 --awake false; {ALONE}; dark HEADLESS-2; ipc monitor right --awake true', '0,720'),
        ('a mirror that was moved', f'{MIRROR}; ipc monitor HEADLESS-2 --position 0,900; {ALONE}', '0,900'),
        ('off, and moved', f'{OFF}; ipc monitor HEADLESS-2 --position 0,900; {ON}', '0,900'),
        ('the file took it from a mirror', f'reload {LEFT % ("left", ", position = {0, 0}")}{RIGHT % ("right", ", position = {0, 720}")}; {MIRROR}; '
         f'reload {LEFT % ("left", ", position = {0, 0}")}{RIGHT % ("right", "")}; {ALONE}', '1280,0'))],
    ('automatic, it is beside the others', f'{MIRROR}; ipc monitor left --position 100,0; {ALONE}; ipc monitor left --position 0,0', '*left@0,0 right@1280,0'),
    ('one that lies over it is a mirror of it', f'ipc monitor right --position 1280,0; {MIRROR}; {ALONE}; monitors SIGUSR2 3; ipc monitor HEADLESS-3 --scale 2 --position 1380,50',
     '*left@0,0 right@1280,0 HEADLESS-3~right@1380,50'),
    *[(f'back at a place that another one has now, after {what}', f'ipc monitor HEADLESS-3 --position 1280,720; {away}; ipc monitor HEADLESS-3 --position 1280,0; {back}',
       '*left@0,0 right@1280,0 HEADLESS-3~right@1280,0') for what, away, back in (('off', OFF, ON), ('a mirror', MIRROR, ALONE))],
    # In a row again, and left is the larger one
    *[(f'back over one that has a mirror, after {what}', f'{IN_A_ROW}; {away}; ipc monitor right --position 0,0; ipc monitor HEADLESS-3 --mirror right; {back}',
       '*left@0,0 right@2560,0 HEADLESS-3=right') for what, away, back in (
           ('off', 'ipc monitor left --enabled false', 'ipc monitor HEADLESS-1 --enabled true'),
           ('a mirror', 'ipc monitor left --mirror right', 'ipc monitor HEADLESS-1 --mirror off'))],
    ('back over one that has a mirror of a part: both show their part of it', f'{IN_A_ROW}; ipc monitor left --enabled false; ipc monitor right --position 0,0; '
     'ipc monitor HEADLESS-3 --scale 2 --position 100,100; ipc monitor HEADLESS-1 --enabled true', '*left@0,0 HEADLESS-2~left@0,0 HEADLESS-3~left@100,100'),
    ('awake at a place that another one has now', f'{IN_A_ROW}; {MIRROR}; ipc monitor HEADLESS-2 --awake false; ipc monitor HEADLESS-3 --scale 2 --position 2560,0; {ALONE}; dark HEADLESS-2; ipc monitor right --awake true',
     '*left@0,0 right@2560,0 HEADLESS-3~right@2560,0'),
    ('another one wakes before the source of a part', f'{IN_A_ROW}; ipc monitor HEADLESS-3 --scale 2 --position 100,100; ipc monitor left --awake false; ipc monitor right --awake false; dark HEADLESS-1; dark HEADLESS-2; ipc monitor right --awake true',
     '*left@0,0 right@2560,0 HEADLESS-3~left@100,100'),
    ('and then the source', 'ipc monitor left --awake true --scale 1', '*left@0,0 right@2560,0 HEADLESS-3~left@100,100'),
    ('and alone', f'monitors SIGHUP 2; reload {NAMES}; ipc monitor left --position 0,0; ipc monitor right --position 1280,0', '*left@0,0 right@1280,0'),
    # The source shows a subspace of its mirror and goes. The mirror takes that subspace back, and the
    # source shows its own again, with a window that was never on it: that window does not enter the source.
    ('a window that was never on right', f'reload {SPACES} workspace("other", {{"HEADLESS-2"}}); a: open a; node a -w guest; ipc subspace -f other',
     '*left@0,0 right@1280,0, a on left: >guest'),
    ('the source goes', f'node a -w own; ipc monitor left --mirror right; ipc subspace -f guest; reload {SPACES}; monitors SIGHUP 1',
     '*left@0,0, a on left: guest >own'),
    ('and is back', 'monitors SIGUSR2 2; ipc monitor left --position 0,0', None),
    *comes_back(),
    ('a reload names a mirror', f'ipc monitor HEADLESS-2 {AWAY[0][0]}; reload {LEFT % ("left", "")}{RIGHT % ("file2", "")}; ipc monitor file2 --position 1280,0',
     '*left@0,0 file2@1280,0, a on left: >2'),
    ('a reload turns it on', f'ipc monitor HEADLESS-2 --enabled false; reload {LEFT % ("left", "")}{RIGHT % ("file", ", enabled = true")}; '
     'ipc monitor file --position 1280,0', '*left@0,0 file@1280,0, a on left: >2'),
    ('the other one took its name', 'ipc monitor HEADLESS-2 -n given; ipc monitor given --position 100,50; ipc monitor HEADLESS-1 -n given; '
     'ipc monitor given --position 0,0', '*given@0,0 HEADLESS-2~given@100,50, a on given: >2'),
    ('so it has the one of the file', 'ipc monitor HEADLESS-2 --position 1280,0', '*given@0,0 file@1280,0, a on given: >2'),
]


class Mirror(Stage):
    frames = 0

    def all(self):
        return self.query('--perf')['monitors']

    def draws(self):
        """The mirror draws a new frame of its source."""
        def drawn():
            mirror = self.all()['HEADLESS-2']
            return mirror['mirror_showing'] and mirror['mirror_frames'] > self.frames
        self.until(drawn, self.all)
        self.frames = 0

    def count(self):
        self.frames = self.all()['HEADLESS-2']['mirror_frames']

    def rests(self):
        """It draws no more: nothing tells that, so it gets time to do it."""
        def still():
            before = self.all()['HEADLESS-2']['mirror_frames']
            time.sleep(.2)
            return self.all()['HEADLESS-2']['mirror_frames'] == before
        self.until(still, self.all)

    def one_output(self):
        """No client may get a mirror as an output: wlroots stops when one is not in the layout."""
        assert self.capture()[:2] == (1280, 720)

    def config(self, key, value=''):
        self.ipc('config', key, value)

    def reload(self, *text):
        (self.path/'config/shale/init.lua').write_text(STILL + ' '.join(text))
        self.signal(signal.SIGUSR1)

    def dark(self, connector):
        self.until(lambda: not next(m for m in self.state().monitors.values() if m['connector'] == connector)['awake'], f'{connector} to sleep')

    def gone(self):
        assert all(m['connector'] != 'HEADLESS-2' or not m['in_use'] for m in self.state().monitors.values()), self.stream.monitors

    def refused(self, *args):
        try:
            self.ipc('monitor', *args)
        except Failed:
            return
        raise AssertionError(f'{args} is no error')

    def says(self):
        state = self.state()
        found = {m['connector']: m for m in state.monitors.values()}
        text = []
        for connector, output in sorted(self.all().items()):
            monitor, source = found.get(connector), output.get('mirror_of')
            if source:
                part = output['mirror_region']
                text.append(connector + ('~' if part else '=') + found[source]['name'] + ('@{x},{y}'.format(**part) if part else ''))
                assert not monitor or not monitor['in_use'] and monitor['mirror_of'] == found[source]['id'], (monitor, output)
            elif monitor and monitor['in_use']:
                text.append('*' * monitor['primary'] + monitor['name'] + '@{x},{y}'.format(**monitor['box']))
                assert monitor['mirror_of'] is None, monitor
        text = ' '.join(text)
        for window in state.windows.values():
            spaces = sorted((s for s in state.subspaces.values() if s['monitor'] == window['monitor']), key=lambda s: s['order'])
            text += f', a on {state.monitors[str(window["monitor"])]["name"]}: ' + ' '.join(
                '>' * (s['id'] == window['subspace']) + s['name'] for s in spaces)
        return text


STILL = 'config{["idle.power_fade_ms"] = 0, ["animation.profile"] = "none", border_width = 0, outer_gap = 0}\n'
with Mirror(STILL + NAMES) as stage:
    stage.named['hand'] = stage.hand
    stage.start('a')
    for what, steps, want in ROWS:
        stage.do(steps)
        got = stage.says()
        assert want in (None, got), f'{what}:\n  got  {got}\n  want {want}'


TURNS = ('normal', '90', '180', '270', 'flipped', 'flipped-90', 'flipped-180', 'flipped-270')
SOURCE, WHOLE, PART = 'HEADLESS-1', 'HEADLESS-2', 'HEADLESS-3'
CUT = 400, 200, 320, 240  # what PART shows: over a corner of SOURCE, so that some of it is black


class Turned(Stage):
    border = 4

    def turn(self, monitor, turn, width, height):
        """It is as large as before for the windows."""
        mode = f'{height}x{width}' if turn.endswith(('90', '270')) else f'{width}x{height}'
        self.ipc('monitor', monitor, '--mode', mode, '--transform', turn)

    def upright(self, monitor, turn):
        """The rows of pixels as a person sees them on the turned glass, from the memory of the monitor."""
        path, *numbers = (self.path/monitor).read_text().split()
        offset, stride, width, height = map(int, numbers)
        try:
            with open(path, 'rb') as memory:
                pixels = array.array('I', os.pread(memory.fileno(), stride * height, offset))
        except OSError:  # there is a newer one
            return []
        if turn.endswith(('90', '270')):
            rows = [pixels[x::stride // 4] for x in range(width)]
        else:
            rows = [pixels[y * stride // 4:][:width] for y in range(height)]
        return [row[::-1] if turn in ('90', '180', 'flipped', 'flipped-270') else row
                for row in (rows[::-1] if turn in ('180', '270', 'flipped-180', 'flipped-270') else rows)]


def difference(got, want):
    """The largest one of a color. The blur of a turned monitor rounds another way: at most 2."""
    if [*map(len, got)] != [*map(len, want)]:
        return 255  # a frame of before
    pixels = {(a, b) for one, other in zip(got, want) if one != other for a, b in zip(one, other) if a != b}
    return max((abs((a >> byte & 255) - (b >> byte & 255)) for a, b in pixels for byte in (0, 8, 16)), default=0)


def turns(stage):
    """The source in each turn, one mirror with black above and below, and one of a part, both with a turn of their own."""
    stage.start('a')
    stage.do('a: layer back background 0; a: layer glass top 96 bar; a: open a; a: open b; a: open c; node c --place 240,100,160x120; a: blink b; rest; '
             f'ipc monitor {SOURCE} --mode 640x360; ipc monitor {WHOLE} --mode 640x640; '
             f'ipc monitor {WHOLE} --mirror {SOURCE}; ipc monitor {SOURCE} --position 0,0; ipc monitor {PART} --mode {CUT[2]}x{CUT[3]} --position {CUT[0]},{CUT[1]}')
    stage.still()
    straight = stage.upright(SOURCE, 'normal')
    assert len(set().union(*straight)) > 100, 'no blur and no round corners'
    left, top, width, height = CUT

    def beyond(source):
        rows = [[pixel & 0xffffff for pixel in row[left:]] + [0] * (left + width - 640) for row in source[top:]]
        return rows + [[0] * width] * (top + height - 360)

    for i, turn in enumerate(TURNS):
        whole, part = TURNS[(3 * i + 1) % 8], TURNS[(5 * i + 2) % 8]
        stage.turn(SOURCE, turn, 640, 360)
        stage.turn(WHOLE, whole, 640, 640)
        stage.turn(PART, part, width, height)

        def wrong():
            source, copy, cut = stage.upright(SOURCE, turn), stage.upright(WHOLE, whole), stage.upright(PART, part)
            return {name: by for name, by, most in (
                (f'{turn}', difference(source, straight), 2),
                (f'its mirror in {whole}', difference(copy[140:500], source), 0),
                ('black above and below it', max((pixel & 0xffffff for pixel in set().union(*copy[:140], *copy[500:])), default=0), 0),
                (f'its part in {part}', difference([[pixel & 0xffffff for pixel in row] for row in cut], beyond(source)), 0)) if by > most}
        stage.until(lambda: not wrong(), lambda: f'the picture of the turned monitors: {wrong()}')


if FAKES:  # the release build tells nothing about the glass
    with_turns = Turned('''config{["corner.radius"] = 24, focused_border_color = "#5CC4C4,#C678DD,#FFFFFF,30deg", ["blur.enabled"] = true, ["blur.noise"] = 0, inner_gap = 10,
    ["underscan.left"] = 30, ["underscan.top"] = 50, ["underscan.right"] = 12}
rule("glass", {blur = true, blur_ignore_transparent = true})
rule("c", {state = "floating", opacity = 0.6, blur = true})''', WLR_HEADLESS_OUTPUTS='3')
    with_turns.watch_glass()
    with with_turns:
        turns(with_turns)
