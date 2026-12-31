#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Each frame of a change of size. The windows of a layout change together, once the slowest one has drawn
its new size, and after LIMIT without it. Content has its own size, cut by the box, and no frame shows a gap in a window.
What is one picture, as a film, covers its box while that gets smaller, and no frame shows it twice, or larger than it has to be.

resize_frames.py together|limit|drag|ends|again"""
import itertools
import os
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import share  # noqa: E402
from stage import RIGHT, Stage  # noqa: E402

LIMIT, LATE = 150, 40  # ms
# A limit so many times slower: a busy machine is late by some ms, and not by a part of the limit. limit() divides what it measures. What
# waits for the limit costs the test all of it, and what does not wait starts at once.
WAITS, AT_ONCE = 20, 100
OPEN, COVERS = 'open', 'covers'
W, H, ROW = 1280, 720, 360
MINIMUM = 640  # of the window m
CONFIG = '''config{["corner.radius"] = 0, ["tabs.enabled"] = true, ["tabs.new_window"] = "beside"}
animation("glide", {open = {duration_ms = 0}, close = {duration_ms = 0},
                  geometry = {tracks = {"scale"}, duration_ms = 240, curve = "linear"}})
animation("slow", {geometry = {tracks = {"scale"}, duration_ms = 960, curve = "linear"}})
animation("stands", {geometry = {tracks = {"scale"}, duration_ms = 600000, curve = "linear"}})
workspace("one", {"HEADLESS-1"}) workspace("two", {"HEADLESS-1"})
'''


class Frames(Stage):
    at_rest = {}  # what prepare() left there, by letter

    def __init__(self):
        super().__init__(CONFIG, WLR_HEADLESS_OUTPUTS='1')
        self.watch_glass()
        (self.path/'row').write_text(str(ROW))
        self.log_rows = self.path/'HEADLESS-1.rows'

    def open(self, name, *how):
        client = self.named.get(name) or self.start(name)
        client('stripes')
        client('open', name, *how)
        self.wait(lambda: name in self.windows(), f'the window {name}')

    def close(self, name):
        self.named.pop(name)('close', name)

    def unmap(self, name):
        self.named[name]('unmap', name)
        self.until(lambda: name not in self.windows(), f'the end of {name}')

    def locked(self):
        self.wait(lambda: self.hand.take('locked'), 'the lock')

    @staticmethod
    def now():
        return time.clock_gettime_ns(time.CLOCK_MONOTONIC) // 1000000

    def last(self):
        """The windows in the last frame."""
        return self.frames(0)[-1][1]

    def clear(self):
        for name in list(self.named):  # also those in the scratchpad
            self.close(name)
        self.until(lambda: not self.windows(), 'the end of all windows')

    def freeze(self, *names):
        for name in names:
            self.named[name]('freeze', name)

    def thaw(self, *names):
        for name in names:
            self.named[name]('sync')  # it has the size that it answers
            if name == 'm':  # it cannot be smaller
                self.named[name]('take', name, str(MINIMUM), str(H))
            else:
                self.named[name]('thaw', name)

    def stop(self, name):
        """It answers nothing before go, and then one request after the other, as a busy program does."""
        os.kill(self.named[name].process.pid, signal.SIGSTOP)

    def go(self, name):
        os.kill(self.named[name].process.pid, signal.SIGCONT)

    def sleep(self, ms):
        time.sleep(int(ms) / 1000)

    def frames(self, since):
        """[(ms, {letter: (x, width, width of its content)}, ground, wrong)] of each frame since then. A window whose
        box still gets smaller has its new content, and beside it the old picture: then the width is of that."""
        found, self.mixed = [], {}  # when a window was of two pictures, by letter
        for line in self.log_rows.read_text().splitlines():
            ms, *runs = line.split()
            if int(ms) < since:
                continue
            x, windows, wrong, ground, old = 0, {}, [], [], {}
            parts = [(int(color, 16), int(width)) for color, width in (run.split(':') for run in runs)]
            names = [chr(96 + ((value >> 16) + 1 >> 3)) if value >> 16 else None for value, _ in parts]
            for (value, width), before, name, after in zip(parts, [None, *names], names, [*names[1:], None]):
                if name is None:
                    ground.append((x, width))
                else:
                    left, wide, before_it = windows.get(name, (x, 0, (value & 255) * 8))
                    drawn = (value & 255) * 8
                    if drawn != before_it:
                        old[name] = old.get(name, 0) + 1
                        if drawn < before_it or old[name] > 1:
                            wrong.append(f'{name} has a wrong picture: {drawn} right of {before_it}')
                    if left + wide != x:
                        wrong.append(f'{name} has a hole')
                    windows[name] = left, x + width - left, drawn
                    # Its first and its last stripe can be cut.
                    if width > 8 or before == name == after and width < 8 and x + width < left + drawn:
                        wrong.append(f'{name} is stretched: a stripe of {width}')
                x += width
            # A run of one or two is where two stripes meet in a scaled picture.
            fades = {name for (value, _), name in zip(parts, names) if name and value >> 8 & 255 not in (0, 0x80)}
            wrong = [fault for fault in wrong if fault[0] not in fades]  # the old picture over the new one: the colors are of both
            wrong += [f'{name} shows twice' for name in old if name not in fades]
            for name in {name for (value, width), name in zip(parts, names) if name in fades and width > 2 and 8 < value >> 8 & 127 < 120}:
                self.mixed.setdefault(name, []).append(int(ms) - since)
            wrong += [f'{name} fades over itself' for (value, width), name in zip(parts, names) if name in fades and name in self.at_rest and width > 2
                      and (value & 255) * 8 == self.at_rest[name][2] and 8 < value >> 8 & 127 < 120]
            wrong += [f'{name} has a color of no picture: {value:06x}' for (value, width), name in zip(parts, names) if name and width > 2 and 1 < value >> 16 & 7 < 7]
            found.append((int(ms) - since, windows, ground, wrong))
        return found

    def prepare(self, before, profile):
        """Alone on the monitor, at rest, and with the animation for what comes next."""
        self.clear()
        self.do(f'ipc config animation.profile none; {before}{"" if before.count("freeze") > before.count("thaw") else "; rest"}; still')
        self.do(f'ipc config animation.profile {profile}')

    def change(self, step, *late, after=LATE, until=None, most=0):
        """The frames of a step. The late windows answer after so many ms; None: never. until: what has to be there before the end, for so many ms at most."""
        self.freeze(*late)
        self.at_rest = self.last()
        since = self.since = self.now()
        step() if callable(step) else self.do(step)
        if after is not None:
            time.sleep(after / 1000)
            self.thaw(*late)
            self.settle()  # shale has the answers
        while until and until() is None and self.now() < since + most:
            time.sleep(.05)
        time.sleep(.5)
        self.still()
        return self.frames(since)


# what is there, what changes, the windows that answer late. OPEN: the ground can be seen between the windows. COVERS: the window that gets
# smaller is one picture.
CHANGES = {
    'a split moves': ('open a; open b', 'node a -r 0.3', 'b'),
    'both are late': ('open a; open b', 'node a -r 0.7', 'ab'),
    'a split moves two times': ('open a; open b', 'stop a; node a -r 0.3; node a -r 0.7; go a', 'b'),
    'it draws only after a frame': ('open a; open b; a: pace', 'stop a; node a -r 0.3; node a -r 0.7; go a', 'b'),
    'it moves and comes back': ('open a; open b', 'stop a; node a -r 0.3; node a -r 0.5; go a', 'b'),
    'a neighbour closes': ('open a; open b; node b -p east; open c', 'close c', 'b', OPEN),
    'a neighbour opens': ('open a; open b; node b -p east', 'open c', 'b'),
    'a float becomes a tile': ('open a; open b; node b -t floating; node b -v 0 -100', 'node b -t tiled', 'ab', OPEN),
    'a tile becomes fullscreen': ('open a; open b', 'node b -t fullscreen', 'b'),
    'and comes back': ('open a; open b; node b -t fullscreen', 'node b -t tiled', 'b', COVERS),
    'a tile is maximized': ('open a; open b', 'node b -t maximized', 'b'),
    'and leaves that': ('open a; open b; node b -t maximized', 'node b -t maximized', 'b', COVERS),
    'another tile gets the focus': ('open a; open b; node b -t maximized', 'node a -f', 'b', COVERS),
    'one beside it is maximized, while it waits': ('open a; open b', 'node a -r 0.3; node a -t maximized', 'b'),
    'a program is wider than its tile': ('open a; open m; node a -r 0.3', 'node a -r 0.7', 'm'),
    'two unequal tiles swap': ('open a; open b; node a -r 0.7; node a -f; node a -p south; node a -o 0.3; open c', 'node c -s b', 'b', OPEN),
    'another tab': ('open a; open b; node b --tab a', 'node a -f', ''),
    'another tab, and the row changes its size': ('open a; open b; node b --tab a; open c', 'close c; node a -f', 'ab', OPEN),
    'the tab that shows closes': ('open a; open b; node b --tab a', 'close b', ''),
    'the tab that shows leaves': ('open a; open b; node b --tab a', 'node b --untab', 'ab', OPEN),
    'its content is a surface of its own': ('open a gtk; open b gtk', 'node a -r 0.3', 'ab'),
    'and it leaves fullscreen': ('open a gtk; open b gtk; node b -t fullscreen', 'node b -t tiled', 'b', COVERS),
    'a float leaves fullscreen': ('open a; node a -t floating; node a -t fullscreen', 'node a -t fullscreen', '', OPEN, COVERS),
    'a film gets smaller': ('open a; open b; b: film b; b: draw b', 'node a -r 0.7', '', COVERS),
}

# Without an animation all of it changes in one frame: each row has another reason to wait, or not to. The others differ only on the way.
NOT_ANIMATED = ('a split moves', 'both are late', 'a split moves two times', 'it moves and comes back', 'a neighbour closes', 'a neighbour opens',
               'a float becomes a tile', 'a tile becomes fullscreen', 'and comes back', 'one beside it is maximized, while it waits',
               'two unequal tiles swap', 'another tab, and the row changes its size', 'its content is a surface of its own')

# As browsers do, it has a new geometry and still the picture of the last size, or a part of it. Nobody sees that drawn larger.
BROWSERS = {
    f'it leaves fullscreen, {name}': (f'open a; open b{kind}; b: late b {how}; node b -t fullscreen', 'node b -t tiled', '', COVERS)
    for name, kind, how in (('its geometry is first', '', 'first'), ('its geometry comes with an old picture', '', 'with'),
                            ('its page has no new layout', '', 'page'), ('nor in a subsurface', ' gtk', 'page'),
                            ('its picture in a subsurface is late', ' gtk', 'first'), ('only its shadow has the new size', ' gtk', 'with'),
                            ('a viewport is late', '', 'with view'), ('a viewport in a subsurface is late', ' gtk', 'with view'),
                            ('a dark surface is below its picture', ' dark', 'page'))}
BROWSERS |= {
    f'it leaves fullscreen, {name}': (f'open a; open b{kind}; node b -t fullscreen', step, late, COVERS)
    for name, kind, step, late in (('its shadow is wider at the right', ' uneven', 'node b -t tiled', ''),
                                   ('it answers in the middle of the way', '', 'node b -t tiled', 'b'),
                                   ('it gets smaller again, and does not answer', '', 'node b -t tiled; sleep 450; stop b; node a -r 0.7; sleep 1100; go b', ''))}


def faults(frames, is_open=False, covers=False):
    """What is wrong in the pictures, each fault once with its first frame."""
    seen = {}
    for ms, windows, ground, wrong in frames:
        rests = windows == frames[-1][1]
        gaps = [] if is_open else [f'a gap of {width} at {x}' for x, width in ground if width > 14]  # both pads
        small = [f'{name} fills {wide} with {drawn}' for name, (x, wide, drawn) in windows.items() if wide > drawn + 7]
        wrong = [fault for fault in wrong if not is_open or 'hole' not in fault]  # a floating window can lie over it
        if covers and not rests:
            small = []
            wrong = [fault for fault in wrong if 'stretched' not in fault]
        elif not covers:
            wrong = [fault for fault in wrong if 'twice' not in fault]
        for fault in wrong + gaps + small:
            seen.setdefault(' '.join(fault.split()[:2]), f'{fault} at {ms} ms')
    return list(seen.values())


def together(stage):
    wrong = []
    (stage.path/'slow').write_text(f'{LIMIT} {AT_ONCE}')  # all answers come before the limit
    for profile, (what, (before, step, late, *how)) in share([*itertools.product(('glide',), CHANGES.items()), *(('none', (what, CHANGES[what])) for what in NOT_ANIMATED),
                                                        *itertools.product(('slow',), BROWSERS.items())]):
        stage.prepare(before, profile)
        frames = stage.change(step, *late, after=LIMIT + 480 if late and what in BROWSERS else LATE)
        print(f'{profile}, {what}: {[(ms, w, g) for ms, w, g, _ in frames]}'[:1500], flush=True)
        found = faults(frames, OPEN in how, COVERS in how)
        end = frames[-1][1]
        if not late:  # a part of the last page is another picture
            found = [fault for fault in found if 'fades over itself' not in fault]
        if what in BROWSERS:
            before_it, stripes = stage.at_rest['b'][2], []
            for ms, windows, _, wrong_there in frames:
                if 'b' in windows and windows['b'][2] == before_it:
                    stripes += [(int(fault.split()[-1]), ms) for fault in wrong_there if fault.startswith('b is stretched')]
            mixed = stage.mixed.get('b', [0])
            if mixed[-1] - mixed[0] > 400:  # a third of the animation is 320
                found.append(f'two pictures show from {mixed[0]} to {mixed[-1]} ms')
            if any(width > 9 for width, _ in stripes):
                found.append(f'the picture of the last size is drawn larger: (stripe, ms) {max(stripes)}')
            if 'b' in end and end['b'][2] != end['b'][1]:
                found.append(f'the picture of the last size stays: {end["b"]}')
        changes = {name for name in end if name in stage.at_rest and stage.at_rest[name] != end[name]}
        for name in changes:
            places = [windows[name][0] for _, windows, _, _ in frames if name in windows]
            if places[0] != end[name][0] in places and set(places[places.index(end[name][0]):]) != {end[name][0]}:
                found.append(f'{name} leaves its new place again: {places}')
            (x0, wide0, _), (x1, wide1, _) = stage.at_rest[name], end[name]
            if x0 < x1 and wide1 < wide0:  # nothing hides its left edge, and that tells how large its box is
                beside = [(ms, *windows[name][:2]) for ms, windows, _, _ in frames if name in windows
                          and windows[name][1] > wide0 + (wide1 - wide0) * (windows[name][0] - x0) / (x1 - x0) + 4]
                if beside:
                    found.append(f'{name} is drawn beside its box: (ms, x, width) {beside[0]}')
        if profile == 'none':  # all of it is old, or all of it is new
            for ms, windows, _, _ in frames:
                now = {name: windows.get(name) for name in changes}
                if now not in ({name: stage.at_rest[name] for name in changes}, {name: end[name] for name in changes}) and what != 'a neighbour opens':
                    found.append(f'at {ms} ms some are old and some are new: {now}')
                    break
        if found:
            wrong.append(f'{profile}, {what}: ' + '; '.join(found))
    return wrong


def limit(stage):
    """b never answers. The others wait for it once, and only for a change of its size."""
    wrong, slow = [], stage.path/'slow'

    def start():
        """When the first window has another place, in ms of a machine with the right limit."""
        old = {name: place[:2] for name, place in stage.at_rest.items()}
        return next((ms / times for ms, windows, _, _ in stage.frames(stage.since)
                     if any(windows.get(name, (0, 0))[:2] != place for name, place in old.items())), None)
    rows = [  # what, before, the change, when it may start
        ('the first change', 'open a; open b', 'node a -r 0.3', (LIMIT - 5, LIMIT + 60)),
        ('the next one', 'open a; open b; freeze b; node a -r 0.4; still', 'node a -r 0.3', (0, 60)),
        ('after an answer', 'open a; open b; freeze b; node a -r 0.4; still; thaw b; rest', 'node a -r 0.3', (LIMIT - 5, LIMIT + 60)),
        ('the other one draws on and on', 'open a; open b', 'node a -r 0.3' + '; a: draw a' * 10, (0, LIMIT - 30)),
        ('a window opens', 'open a; open b; node b -p east', 'open c', (0, 60)),
        ('one beside it is maximized', 'open a; open b', 'node a -t maximized', (0, 60)),
        ('one beside it is maximized, while it waits', 'open a; open b', 'node a -r 0.3; node a -t maximized', (0, 60)),
        ('a floating window moves', 'open a; open b; node b -t floating', 'node b -v 100 0', (0, 60)),
        ('a row of columns moves', 'ipc subspace -l columns; open a; open b; open c; open d', 'node a -f', (0, 60)),
    ]
    # Without an animation the window that shrinks has to answer too, and one that opens still waits for nobody.
    for profile, (what, before, step, (first, last)) in share([*(('glide', row) for row in rows), *(('none', row) for row in rows if row[0] in ('the first change', 'a window opens'))]):
        tries, times = [], WAITS if first > 0 else AT_ONCE
        for _ in range(4):  # a busy machine is late too
            stage.prepare(before, profile)
            slow.write_text(f'{LIMIT} {times}')
            frames = stage.change(step, 'b', after=None, until=start, most=2 * LIMIT * times)
            slow.unlink()
            stage.do('ipc subspace -l tree')
            tries.append(start())
            if tries[-1] is None or tries[-1] <= last or last < LIMIT <= tries[-1]:
                break  # after the limit: that is no busy machine
        stretched = [fault for fault in faults(frames, True) if 'stretched' in fault]
        print(f'{profile}, {what}: starts after {tries} ms', flush=True)
        if tries[-1] is None or not first <= tries[-1] <= last or stretched:
            wrong.append(f'{profile}, {what}: starts after {tries} ms, not in {first} to {last}; {stretched}')
    return wrong


def drag(stage):
    """The box is under the pointer in the next frame, also when a client never answers, and the picture is cut."""
    wrong = []
    for what, before, start, edge in (
            ('a split', 'open a; open b', 630, lambda windows: sum(windows['a'][:2])),
            ('a floating window', 'open a; open b; node b -t floating', 950, lambda windows: sum(windows['b'][:2]))):
        stage.prepare(before, 'glide')
        stage.freeze('b')
        x = start
        stage.do(f'hand modifiers 64; move {x} {ROW}; press {RIGHT}; hand sync')
        reach = edge(stage.last()) - x
        for step in -30, -30, 50, -40, 50:
            old = edge(stage.last())
            since = stage.now()
            stage.pointer_by(str(step), '0')
            x += step
            stage.still()
            frames = stage.frames(since)
            edges = [edge(windows) for _, windows, _, _ in frames]
            found = [fault for fault in faults(frames, True) if 'stretched' in fault]
            # A ratio rounds. No frame is on the way there.
            if not edges or any(edge != old and abs(edge - x - reach) > 3 for edge in edges) or edges[-1] == old or found:
                wrong.append(f'{what}: {step} px moves the edge from {old} to {edges}, not {x + reach}; {found}')
        stage.do(f'release {RIGHT}; hand modifiers 0')
    return wrong


def ends(stage):
    """A client whose commit waits goes on in each end of the wait: it gets the frame that it asked for."""
    wrong = []
    rows = [
        ('at the limit', 'still'),
        ('its workspace is hidden and comes back', 'ipc subspace -f two; ipc subspace -f one'),
        ('the session is locked', 'hand lock; locked; hand unlock'),
        ('its monitor goes and comes', 'monitors SIGHUP 0; monitors SIGUSR2 1'),
        ('the other window ends', 'close b'),
        ('the other window gets the focus', 'node b -f'),
        ('the other window is maximized, and not any more', 'node b -t maximized; node b -t maximized'),
        ('it goes to another workspace', 'node a -w two; ipc subspace -f two; node a -w one; ipc subspace -f one'),
        ('the Overview opens', 'ipc overview open; ipc overview close'),
        ('it is minimized and comes back', 'node a -g minimized=on; node a -g minimized=off'),
        ('it floats', 'node a -t floating'),
        ('it floats, its client chooses the size, and it moves', 'ipc config floating.width_ratio 0.53; node a -t floating; a: sync; node a -v 10 10'),
        ('and it is hidden', 'node a -t floating; a: sync; ipc subspace -f two; ipc subspace -f one'),
        ('it leaves the view in columns, and the fingers bring it back',
         'ipc config gestures.follow_fingers true; ipc subspace -l columns; node a -r 1; node b -r 1; node b -f; fake swipe begin 3; '
         'fake swipe update 400 0 900; fake swipe update 400 0 920; fake swipe end 1300; ipc subspace -l tree'),
        ('it goes to the scratchpad and comes back', 'ipc scratchpad move a; ipc scratchpad toggle a'),
        ('somebody records it', 'hand capture a'),
        ('it unmaps', 'unmap a; open a'),
    ]
    # It shrinks, so its commit waits for b. The first rows are the ways to end that: also without an animation, and when it was maximized.
    changes = [('glide', '', 'node a -r 0.3', row) for row in rows]
    changes += [('none', '', 'node a -r 0.3', row) for row in rows[:3]] + [('glide', '; node a -t maximized', 'node a -t maximized', row) for row in rows[:3]]
    for profile, before, step, (what, steps) in share(changes):
        stage.prepare('open a; open b' + before, profile)
        stage.freeze('b')
        stage.do(f'{step}; a: sync; {steps}; a: sync')
        a = stage.named['a']
        a.events.clear()
        a('draw', 'a')
        try:
            stage.wait(lambda: a.take('frame a'), f'a frame of a')
        except AssertionError as error:
            wrong.append(f'{profile}, {before} {step}, {what}: {error}')
            return wrong
        print(f'{profile}, {before} {step}, {what}: goes on', flush=True)
    return wrong


def again(stage):
    """Something happens while a window shrinks: it has one old picture at most on the way, and none at the end."""
    wrong = []
    rows = [
        ('it shrinks more', 'node a -r 0.3'),
        ('a film shrinks more', 'node a -r 0.3', '; a: film a; a: draw a'),
        ('it grows again', 'node a -r 0.6'),
        ('it grows a bit, late', 'freeze a; node a -r 0.55; thaw a'),
        ('it floats', 'node a -t floating'),
        ('it is fullscreen', 'node a -t fullscreen'),
        ('it is maximized', 'node a -t maximized'),
        ('its neighbour is maximized', 'node b -t maximized'),
        ('its neighbour closes', 'close b'),
        ('it closes', 'close a'),
        ('it unmaps and comes back', 'unmap a; open a'),
        ('its workspace is hidden and comes back', 'ipc subspace -f two; ipc subspace -f one'),
        ('it is minimized and comes back', 'node a -g minimized=on; node a -g minimized=off'),
        ('the session is locked', 'hand lock; locked; hand unlock'),
        ('the animation is turned off', 'ipc config animation.profile none; node a -r 0.4'),
    ]
    for what, steps, *film in share(rows):
        stage.prepare('open a; open b; node a -r 0.8' + ''.join(film), 'glide')
        since = stage.now()
        stage.do('node a -r 0.5')
        time.sleep(.1)
        halfway = stage.last()
        stage.do(steps)
        time.sleep(.5)
        stage.still()
        frames = stage.frames(since)
        fades = 'subspace' in steps or 'lock' in steps  # other colors on the way
        found = [] if fades else [fault for fault in faults(frames, True, film) if any(word in fault for word in ('picture', 'stretched', 'twice'))]
        found += [f'{name} has its old picture at the end: {place}' for name, place in frames[-1][1].items() if abs(place[1] - place[2]) > 7]
        print(f'{what}: halfway {halfway}, at the end {frames[-1][1:3]}', flush=True)
        if found:
            wrong.append(f'{what}: ' + '; '.join(found))
    # It draws a width in steps of 8. Its box has that width when it has answered, and not only when the picture is there.
    stage.prepare('ipc config floating.width_ratio 0.53; open a', 'stands')
    stage.do('node a -t floating')
    width = lambda: stage.windows()['a']['box']['width']  # noqa: E731
    stage.until(lambda: width() % 8 == 2 * stage.border, lambda: f'a box of whole cells, not {width()}')
    print(f'it floats, and its box is {width()} wide', flush=True)
    return wrong


def main():
    with Frames() as stage:
        wrong = globals()[sys.argv[1]](stage)
    assert not wrong, '\n' + '\n'.join(wrong)


main()
