#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The colors of a border. `gradient`: each pixel has the color of its place, at each scale, on a turned monitor and with
each angle, and a gradient is as wide as one color. `states`: the focus, the flags and the rules give the colors, also in
the Overview. `fade`: the way from one color to the next. `dim`: the same for the dimming. `turn`: how much a gradient that turns draws, and what stops it. `places`: below other windows and
on a monitor that shows another picture. `shown`: the states that are no flags, on the glass, as no picture shows a private window. `unplugged`: what
a program records goes. `answers`: a program that does not answer."""
import itertools
import math
import os
import signal
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import pixel  # noqa: E402
from stage import FAKES, Stage  # noqa: E402
from stream import Stream  # noqa: E402

RADIUS = 14
CONFIG = f'''config{{["corner.radius"] = {RADIUS}, outer_gap = 20, borderless_monocle = false, gapless_monocle = false,
    ["overview.selection_color"] = "#00000000"}}
workspace("one", {{"HEADLESS-1"}}) workspace("two", {{"HEADLESS-1"}}) workspace("side", {{"HEADLESS-2"}})
'''


def near(a, b, off=3):
    return all(abs(x - y) <= off for x, y in zip(a, b))


def rgb(color):
    return tuple(bytes.fromhex(color.strip('#')))


def color_at(colors, place):
    place = min(max(place, 0), 1) * (len(colors) - 1)
    first = min(int(place), len(colors) - 2)
    return [a + (b - a) * (place - first) for a, b in zip(colors[first], colors[first + 1])]


def ring(box, scale, border):
    """Pixels in the middle of the border: along the sides and in the arcs."""
    def rounded(value):
        return math.floor(value * scale + .5)
    left, top = rounded(box['x']), rounded(box['y'])
    right, bottom = rounded(box['x'] + box['width']), rounded(box['y'] + box['height'])
    radius, half = (RADIUS + border) * scale, rounded(border) // 2
    for i in range(1, 12):
        x, y = left + (right - left) * i // 12, top + (bottom - top) * i // 12
        yield from ((x, top + half), (x, bottom - 1 - half), (left + half, y), (right - 1 - half, y))
    for (x, dx), (y, dy), degrees in itertools.product([(left + radius, -1), (right - radius, 1)], [(top + radius, -1), (bottom - radius, 1)], (20, 45, 70)):
        far, angle = radius - border * scale / 2, math.radians(degrees)
        yield math.floor(x + dx * far * math.cos(angle)), math.floor(y + dy * far * math.sin(angle))


def wrong_pixels(frame, box, scale, border, colors, degrees):
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    width, height = box['width'] * scale, box['height'] * scale
    for x, y in ring(box, scale, border):
        along = (x + .5 - box['x'] * scale - width / 2) * c + (y + .5 - box['y'] * scale - height / 2) * s
        want = color_at(colors, along / (abs(width * c) + abs(height * s)) + .5)
        got = pixel(frame, x, y)
        if not near(got, want, 4):
            yield f'{got} at {x},{y}, want {[round(v) for v in want]}'


def gradient(stage):
    stage.open('a')
    wrong = []
    turned = '90', '180', '270', 'flipped', 'flipped-90', 'flipped-180', 'flipped-270'
    pairs = '#FF0000,#0000FF', '#FF0000,#00FF00,#0000FF', '#102030,#FFFFFF,#203040,#FF8000,#00FFFF,#800080,#FFFF00,#000000'
    angles = itertools.cycle((0, 45, 90, 137.5, 180, 230, 270, 300, 360))
    cases = [*itertools.product(['normal'], (1, 1.25, 1.5, 2), (3, 5)), *itertools.product(turned, (1, 1.5), [4])]
    for (turn, scale, border), text in zip(cases, itertools.cycle(pairs)):
        stage.border, gap = border, next(gap for gap in range(21, 25) if ((840 if '90' in turn or '270' in turn else 1260) / scale - 2 * gap - 2 * border) % 8 == 0)
        stage.do(f'ipc monitor HEADLESS-1 --mode 1260x840 --transform {turn} --scale {scale}; ipc config outer_gap {gap}; ipc config border_width {border}')
        stage.rest()
        stage.still()
        pictures = []
        for color in '#FF0000', '#FF0000,#FF0000,30deg':
            stage.ipc('config', 'focused_border_color', color)
            pictures.append(stage.capture('HEADLESS-1'))
        if pictures[0] != pictures[1]:
            wrong.append(f'{turn}, scale {scale}, border {border}: two equal colors are not as one')
        for degrees in (next(angles), next(angles)):
            stage.ipc('config', 'focused_border_color', f'{text},{degrees}deg')
            bad = list(wrong_pixels(stage.capture('HEADLESS-1'), stage.windows()['a']['box'], scale, border, [rgb(c) for c in text.split(',')], degrees))
            if bad:
                wrong.append(f'{turn}, scale {scale}, border {border}, {text}, {degrees} degrees: {len(bad)}, ' + '; '.join(bad[:3]))
    return wrong


RED, GREEN, BLUE, WHITE, GREY, BLACK = '#FF0000', '#00FF00', '#0000FF', '#FFFFFF', '#404040', '#000000'
# What is done, and the colors at the left and the right end of the window a. It starts tiled, with the focus.
STATES = [
    ('the focus', f'ipc config focused_border_color {RED}; ipc config unfocused_border_color {GREY}; ipc config urgent_border_color {WHITE}', RED, RED),
    ('a gradient', f'ipc config focused_border_color {RED},{BLUE}', RED, BLUE),
    ('a marked window without a color for it', 'node a -g marked=on', RED, BLUE),
    ('with one', f'ipc config marked_border_color {GREEN}', RED, GREEN),
    ('beside one color', f'ipc config focused_border_color {RED}', RED, GREEN),
    ('and locked', f'node a -g protected=on; ipc config protected_border_color {WHITE}', RED, WHITE),
    ('not marked', 'node a -g marked=off', RED, WHITE),
    ('not locked', 'node a -g protected=off', RED, RED),
    ('it floats', f'ipc config floating_border_color {BLUE}; node a -t floating', RED, BLUE),
    ('and is sticky', f'ipc config sticky_border_color {GREEN}; unset floating_border_color; node a -g sticky=on', RED, GREEN),
    ('it floats and is sticky', f'ipc config floating_border_color {BLUE}', RED, GREEN),
    ('no more', 'unset floating_border_color; node a -g sticky=off; node a -t tiled', RED, RED),
    ('without the focus', 'node a -g marked=on; ipc monitor -f HEADLESS-2', GREY, GREEN),
    ('urgent', 'node a -g urgent=on', WHITE, GREEN),
    ('the focus again, by another monitor', 'ipc monitor -f HEADLESS-1', WHITE, GREEN),
    ('and by its name', 'node a -f', RED, GREEN),
    ('8 colors and a flag', f'ipc config focused_border_color {",".join([RED] * 7 + [BLUE])}', RED, GREEN),
    ('a rule', f'ipc rule -a a focused_border_color={WHITE},{BLUE} marked_border_color={GREY}', WHITE, GREY),
    ('a rule without the flag', 'ipc rule -r all; ipc rule -a a marked_border_color=', RED, BLUE),
    ('without the rule', 'ipc rule -r all', RED, GREEN),
    ('no rule', 'ipc rule -r all; unset marked_border_color; node a -g marked=off', RED, BLUE),
    ('a workspace', f'ipc config -w focused focused_border_color {GREEN},{WHITE}', GREEN, WHITE),
    ('half the opacity', 'ipc rule -a a opacity=0.5', '#008000', '#808080'),
    ('the Overview', 'ipc rule -r all; ipc overview open', GREEN, WHITE),
    ('and back', 'ipc overview close', GREEN, WHITE),
    ('in the scratchpad', f'node a -g marked=on; ipc config marked_border_color {BLUE}; ipc scratchpad move S; ipc scratchpad toggle S', GREEN, BLUE),
]


def states(stage):
    stage.ipc('monitor', '-f', 'HEADLESS-1')
    stage.open('a')
    stage.rest()
    wrong = []
    for what, steps, *want in STATES:
        stage.do(steps)
        for _ in range(20):  # each picture is a frame, and the first one can be too early
            frame = stage.capture('HEADLESS-1')
            row = [pixel(frame, x, 360) for x in range(frame[0])]
            shown = [i for i, color in enumerate(row) if color not in ((0, 0, 0), (26, 26, 26), (128, 128, 128), (64, 64, 64)) or
                     '#%02X%02X%02X' % color in want]
            got = [row[shown[0]], row[shown[-1]]] if shown else []
            if got and all(near(a, rgb(b)) for a, b in zip(got, want)):
                break
        else:
            wrong.append(f'{what}: from {got}, not {want}')
    return wrong


# What is done, the colors at both ends of the border of a, and the states that the stream tells of it.
CYAN, PINK, YELLOW, BROWN = '#00FFFF', '#FF00FF', '#FFFF00', '#804000'
SHOWN = [
    ('no color for them', f'ipc config focused_border_color {RED}; ipc config unfocused_border_color {GREY}; ipc config urgent_border_color {BROWN}', RED, RED, ''),
    ('maximized', f'node a -t maximized; ipc config maximized_border_color {BLUE}', RED, BLUE, 'maximized'),
    ('it keeps the session awake', f'ipc config keeps_awake_border_color {PINK}; a: inhibit a', RED, BLUE, 'maximized keeps_awake'),
    ('no more, on a hidden workspace', 'ipc subspace two -f', None, None, 'maximized'),
    ('and back', 'ipc subspace one -f; node a -t tiled', RED, PINK, 'keeps_awake'),
    ('its rule says no', 'ipc rule -a a idle_inhibit=off', RED, RED, ''),
    ('it has the keys', f'ipc rule -r all; ipc config keyboard_grabbed_border_color {CYAN}; a: shortcuts a', RED, CYAN, 'keeps_awake keyboard_grabbed'),
    ('not without the focus', f'ipc config monitor_focused_border_color {WHITE}; ipc monitor -f HEADLESS-2', WHITE, PINK, 'keeps_awake monitor_focused'),
    ('urgent is above that', 'node a -g urgent=on', BROWN, PINK, 'keeps_awake monitor_focused'),
    ('and again', 'node a -f', RED, CYAN, 'keeps_awake keyboard_grabbed'),
    ('it gives them back', 'a: shortcuts a off', RED, PINK, 'keeps_awake'),
    ('private', f'ipc config private_border_color {BLUE}; ipc rule -a a private=black', RED, BLUE, 'keeps_awake private'),
    ('a recording has no private window', f'ipc config recording_border_color {GREEN}; record wlr', RED, BLUE, 'keeps_awake private'),
    ('but any other one', 'ipc rule -r all', RED, GREEN, 'keeps_awake recording'),
    ('the marks are before that', f'node a -g marked=on; ipc config marked_border_color {WHITE}', RED, GREEN, 'keeps_awake recording'),
    ('the recording ends', 'record_end', RED, WHITE, 'keeps_awake'),
    ('the other protocol', 'record HEADLESS-1', RED, GREEN, 'keeps_awake recording'),
    ('it ends', 'record_end', RED, WHITE, 'keeps_awake'),
    ('the other monitor', 'record HEADLESS-2', RED, WHITE, 'keeps_awake'),
    ('the window itself', 'record_end; record a', RED, GREEN, 'keeps_awake recording'),
    ('also on a hidden workspace', 'ipc subspace two -f', None, None, 'recording'),
    ('and it ends', 'record_end; ipc subspace one -f', RED, WHITE, 'keeps_awake'),
    ('one picture is no recording', 'pictures', RED, WHITE, 'keeps_awake'),
    ('a rule', f'ipc rule -a a keeps_awake_border_color={YELLOW} marked_border_color=', RED, YELLOW, 'keeps_awake'),
    ('a rule for a private one', f'ipc rule -r all; ipc rule -a a private=hide private_border_color={YELLOW}', RED, YELLOW, 'keeps_awake private'),
    ('a rule for a recording', f'ipc rule -r all; ipc rule -a a recording_border_color={YELLOW}; record a', RED, YELLOW, 'keeps_awake recording'),
    ('no color for it', 'ipc rule -r all; ipc rule -a a recording_border_color=', RED, WHITE, 'keeps_awake recording'),
]
TOLD = ('recording', 'private', 'monitor_focused', 'maximized', 'keyboard_grabbed', 'unresponsive', 'keeps_awake')


def shown_states(stage):
    stage.do('open a; rest')
    wrong = []

    def ends():
        box = stage.windows()['a']['box']
        return tuple('#' + stage.shown('HEADLESS-1', x, 360, 1, 1).upper() for x in (box['x'] + 1, box['x'] + box['width'] - 2))

    def check(what, want, told):
        def right():
            got = ends() if want[0] else want
            return all(a == b or near(rgb(a), rgb(b)) for a, b in zip(got, want)) and \
                {key for key in TOLD if stage.windows()['a'][key]} == set(told.split())
        end = time.monotonic() + 5
        while not right():
            if time.monotonic() > end:
                window = stage.windows()['a']
                wrong.append(f'{what}: {ends()}, not {want}, and {[key for key in TOLD if window.get(key)]}, not {told}')
                return
            time.sleep(.02)
            stage.settle()
    for what, steps, left, right, told in SHOWN:
        stage.do(steps)
        check(what, (left, right), told)
        stage.still()
    # Each state that can be on at once has its place, up to 8 colors: two of the focus make room, and keeps_awake too.
    order = ['maximized', 'floating', 'marked', 'sticky', 'protected', 'keyboard_grabbed', 'recording']
    colors = [WHITE, BLUE, YELLOW, PINK, CYAN, GREY, GREEN]
    for name, color in zip(order, colors):
        stage.ipc('config', f'{name}_border_color', color)
    stage.do(f'ipc rule -r all; ipc config focused_border_color {RED},{BLUE},{BLUE}; a: shortcuts a; node a -t floating; '
             'node a -t maximized; node a -g marked=on; node a -g sticky=on; node a -g protected=on; rest')
    check('all states', (RED, GREEN), 'recording maximized keyboard_grabbed keeps_awake')
    stage.still()  # both ends can have their color before the last flag is drawn
    box = stage.windows()['a']['box']
    seen = ['#' + stage.shown('HEADLESS-1', box['x'] + round(i * box['width'] / 7), box['y'] + 1, 1, 1).upper() for i in range(1, 7)]
    if not all(near(rgb(a), rgb(b), 4) for a, b in zip(seen, colors)):
        wrong.append(f'the colors on the way are {seen}, not {colors}')
    return wrong


def unplugged(stage):
    """What a program records goes while it records: the monitor, all monitors, the window. At the end shale goes."""
    def on():
        return stage.windows()['a']['monitor'].get('connector')

    def told(want, what, name='a'):
        stage.until(lambda: stage.windows()[name]['recording'] == want, f'{what}: recording {want}')

    stage.do(f'ipc config recording_border_color {GREEN}; ipc subspace side -f')
    stage.open('a')
    for what in 'wlr', 'ext', 'window':
        name = on()
        assert name != 'HEADLESS-1'
        stage.do({'wlr': f'record wlr {name}', 'ext': f'record {name}', 'window': 'record a'}[what])
        told(True, what)
        stage.monitors('SIGHUP', 1)
        stage.until(lambda: on() is None, 'a on no monitor')
        told(what == 'window', f'{what}, without the monitor')
        stage.monitors('SIGUSR2', 2)
        stage.until(lambda: on() is not None, 'a on its monitor again')
        stage.still()
        told(what == 'window', f'{what}, with the monitor again')
        stage.record_end()
        told(False, f'{what}, at its end')
    stage.open('b')
    stage.record('b')
    told(True, 'a window that closes', 'b')
    stage.do('b: close b')
    stage.until(lambda: 'b' not in stage.windows(), 'the end of b')
    stage.record_end()
    stage.do('node a -w one; ipc subspace one -f; record wlr; record HEADLESS-1')
    told(True, 'both')
    for count in 1, 0:
        stage.monitors('SIGHUP', count)
    stage.monitors('SIGUSR2', 1)
    stage.until(lambda: stage.windows()['a']['visible'], 'a on the new monitor')
    told(False, 'both, with a new monitor')
    stage.do(f'record wlr {on()}; record {on()}')
    told(True, 'both, on the new monitor')
    return []


def answers(stage):
    """A program that is stopped does not answer when the user turns to it, and wlroots waits 10 s for that. Then it goes on, or it ends."""
    stage.ipc('config', 'focused_border_color', RED)
    stage.ipc('config', 'unfocused_border_color', GREY)
    stage.ipc('rule', '-a', 'a', f'unresponsive_border_color={GREEN}')
    stage.ipc('config', 'unresponsive_border_color', BLUE)
    stage.x11_display()
    stage.open('a')
    stage.open('w')
    for name, kind in ('x', ['answers']), ('old', []):
        stage.start(name, program='X11_TEST_CLIENT_BIN')('open', name, *kind)
        stage.wait(lambda name=name: name in stage.windows(), name)
    stage.still()

    def send(number, *names):
        for name in names:
            os.kill(stage.named[name].process.pid, number)

    def told():
        return {name for name, w in stage.windows().items() if w['unresponsive']}

    def color(name):
        box = stage.windows()[name]['box']
        return '#' + stage.shown('HEADLESS-1', box['x'] + 1, box['y'] + box['height'] // 2, 1, 1).upper()

    def waits(count):  # that of libwayland is there while a Wayland window is unresponsive
        log = stage.log.read_text(errors='replace')
        return (log.count('waits for a late answer'), log.count('waits for no answer')) == (count, count)

    def turn_to_all():
        for name in 'a', 'w', 'x', 'old':  # no client gets a sync: a stopped one has no answer
            stage.node(name, '-f')
        stage.key(30)
    time.sleep(.5)
    assert told() == set() and waits(0)
    send(signal.SIGSTOP, 'a', 'x', 'old')
    turn_to_all()
    stage.wait(lambda: told() == {'a', 'x'}, lambda: f'a and x to be unresponsive, and not {told()}')
    turn_to_all()  # nobody is asked twice
    stage.still()
    assert (color('a'), color('w'), color('x'), color('old')) == (GREEN, GREY, BLUE, RED), [color(name) for name in ('a', 'w', 'x', 'old')]
    send(signal.SIGCONT, 'a', 'x', 'old')
    stage.wait(lambda: told() == set(), 'the late answers')
    stage.still()
    stage.until(lambda: waits(1) and color('a') == color('x') == GREY, 'the end of the wait')
    turn_to_all()  # they answer again
    send(signal.SIGSTOP, 'a', 'x')
    turn_to_all()
    stage.wait(lambda: told() == {'a', 'x'}, 'a and x to be unresponsive again')
    for name in 'a', 'x':
        stage.named.pop(name).kill()
    stage.wait(lambda: stage.windows().keys() == {'w', 'old'}, 'their windows to go')
    stage.until(lambda: waits(2), 'the end of the wait after the end of the program')
    return []


def perf(stage):
    found = stage.query('--perf')
    return found['frames_rendered'], found['damage_px']


def edge(stage, x=1):
    """The color near the left end of the window, and how far in the fade it can be: from the start of the change."""
    box = stage.windows()['a']['box']
    return pixel(stage.capture('HEADLESS-1'), box['x'] + x, box['y'] + box['height'] // 2)


def way(stage, key, look, most, rows):
    """The colors on the way from one to the next, and that it draws at most so many pixels in a frame, and none after it."""
    wrong = []
    for what, start, before, after in rows:
        length = 1200
        stage.ipc('config', key, length)
        stage.still()
        old = perf(stage)
        began = time.monotonic()
        stage.do(start)
        started = time.monotonic()
        for at in 0, .5:  # a busy machine is late: the time around the picture says how far the fade can be
            time.sleep(max(0, began + at * length / 1000 - time.monotonic()))
            low = min((time.monotonic() - started) * 1000 / length, 1) - .06
            got = look(stage)
            high = (time.monotonic() - began) * 1000 / length + .03
            for a, b, seen in zip(rgb(before), rgb(after), got):
                part = (seen - a) / (b - a) if a != b else max(low, 0)
                level = 1 / abs(b - a) if a != b else 0  # a channel is a whole number, so it can be one level off
                if not low - level <= part <= high + level:
                    wrong.append(f'{what}: {got} is {part:.2f} of the way, and not from {low:.2f} to {high:.2f}')
        stage.until(lambda: near(look(stage), rgb(after)), f'{what}: the end')
        stage.still()
        end = perf(stage)
        frames, pixels = (b - a for a, b in zip(old, end))
        print(f'{what}: {frames} frames, {pixels / max(frames, 1):.0f} pixels in each', flush=True)
        if pixels > frames * most + 1280 * 720:  # the client draws once when it gets the focus
            wrong.append(f'{what}: {pixels / frames:.0f} pixels in a frame, and {most} can change')
        time.sleep(.3)
        if perf(stage) != end:
            wrong.append(f'{what}: frames after the end')
    stage.ipc('config', key, '0')
    return wrong


def fade(stage):
    """What starts a fade, the colors at both ends."""
    stage.open('a')
    stage.do(f'rest; ipc config unfocused_border_color {BLUE}; ipc config marked_border_color {GREEN}; ipc config focused_border_color {RED}; still')
    wrong = way(stage, 'border.fade_ms', edge, 2 * (1240 + 680) * 4 + 4 * 20 * 20, [  # with the squares of the corners
        ('the focus goes', 'ipc monitor -f HEADLESS-2', RED, BLUE), ('the focus comes', 'ipc monitor -f HEADLESS-1', BLUE, RED),
        ('another color', f'ipc config focused_border_color {WHITE}', RED, WHITE),
        ('a gradient', f'ipc config focused_border_color {GREEN},{RED},{BLUE}', WHITE, GREEN)])
    stage.do(f'ipc config focused_border_color {RED}')
    if not near(edge(stage), rgb(RED)):
        wrong.append('without a time it is not there at once')
    return wrong


def dim(stage):
    """The same for dim_unfocused, in the middle of the window, which is grey."""
    def middle(stage):
        return pixel(stage.capture('HEADLESS-1'), 640, 360)
    stage.open('a')
    stage.do(f'rest; ipc config dim_unfocused.strength 1; ipc config dim_unfocused.color {GREEN}; ipc config dim_unfocused.urgent_color {BLUE}; still')
    client, half = '#%02X%02X%02X' % middle(stage), '#40BF40'
    wrong = way(stage, 'dim_unfocused.fade_ms', middle, 1280 * 720, [
        ('the focus goes', 'ipc monitor -f HEADLESS-2', client, GREEN), ('it is urgent', 'node a -g urgent=on', GREEN, BLUE),
        ('the focus comes', 'node a -f', BLUE, client),
        ('another strength', 'ipc monitor -f HEADLESS-2; ipc config dim_unfocused.strength .5', client, half)])
    stage.do('ipc monitor -f HEADLESS-1')
    if '#%02X%02X%02X' % middle(stage) != client:
        wrong.append('without a time it is not there at once')
    stage.do('ipc config dim_unfocused.strength 1; ipc config dim_unfocused.fade_ms 3000; still; ipc monitor -f HEADLESS-2')
    time.sleep(1.5)
    looked, start = time.monotonic(), rgb(client)[1]
    there = middle(stage)
    stage.ipc('monitor', '-f', 'HEADLESS-1')
    highest = there[1] + (time.monotonic() - looked) / 3 * (255 - start) + 2  # it went on until the focus came back
    back = middle(stage)
    if not (start + 20 < there[1] < 235 and start < back[1] <= highest):
        wrong.append(f'the focus comes back on the way: from {there} it goes on at {back}, and {highest:.0f} is the most')
    return wrong


def turn(stage, battery=False):
    """How often it draws, what, and when it stops."""
    wrong = []
    stage.open('a')
    stage.do(f'rest; ipc config focused_border_color {RED},{BLUE}; still')
    ring_size = 2 * (1240 + 680) * 4 + 4 * 20 * 20

    def woken():
        return int(Path(f'/proc/{stage.server.pid}/status').read_text().split('\nvoluntary_ctxt_switches:')[1].split()[0])

    def frames(seconds=.6):
        start = time.monotonic()  # before the first count: a frame that comes in between has its time too
        old, wakeups = perf(stage), woken()
        time.sleep(seconds)
        wakeups = woken() - wakeups
        new = perf(stage)
        return new[0] - old[0], new[1] - old[1], time.monotonic() - start, wakeups

    def turns(want, what, first=False):
        if want:  # it goes on by itself. At which rate it does depends on the machine too, so only the most is a rule
            old = perf(stage)[0]
            stage.until(lambda: perf(stage)[0] > old + 5, f'{what}: more frames')
        end = time.monotonic() + 9
        while time.monotonic() < end:
            count, pixels, seconds, wakeups = frames()
            if first and pixels > count * ring_size:  # some of these frames are of the change itself
                continue
            if want or count == 0 and wakeups < 9:  # a timer that goes on has 17
                break
        else:
            wrong.append(f'{what}: {count} frames and {wakeups} wakeups in {seconds:.1f} s')
        if count > 31 * seconds + 1 or pixels > count * ring_size:
            wrong.append(f'{what}: {count} frames in {seconds:.1f} s, {pixels} pixels')
        print(f'{what}: {count} frames, {pixels} pixels', flush=True)
    if battery:
        stage.do('ipc config border.turn_ms 2000')
        for status in 'Charging', 'Discharging', 'Full':
            stage.battery(status)
            stage.fake('power changed')
            turns(status != 'Discharging', status)
        return wrong
    turns(False, 'a gradient that stands still')
    stage.do('ipc config border.turn_ms 2000')
    turns(True, 'it turns')
    for color in RED, BLUE:  # a busy machine takes a picture now and then
        stage.until(lambda: near(edge(stage), rgb(color), 25), f'{color} at the edge in a turn')
    for what, off, on in [
            ('the focus is on another monitor', 'ipc monitor -f HEADLESS-2', 'ipc monitor -f HEADLESS-1'),
            ('one color', f'ipc config focused_border_color {RED}', f'ipc config focused_border_color {RED},{BLUE}'),
            ('another workspace', 'ipc subspace -f two', 'ipc subspace -f one'),
            ('fullscreen', 'node a -t fullscreen', 'node a -t tiled'),
            ('monocle without a border', 'ipc config borderless_monocle true; ipc subspace -l monocle', 'ipc subspace -l tree'),
            ('the Overview', 'ipc overview open', 'ipc overview close'),
            ('no turn', 'ipc config border.turn_ms 0', 'ipc config border.turn_ms 2000'),
            # A real monitor is a new one after that, and draws. The headless one needs the pointer.
            *([('a text console', 'fake session off', 'fake session on; move 200 200')] if FAKES else []),
            ('the session is idle', 'idle_after 300', 'move 300 300'),
            ('the session is locked', 'lock', '')]:
        stage.do(off)
        turns(False, what)
        stage.do(on)
        if on:
            turns(True, f'after: {what}', first=True)
    return wrong


def places(stage):
    """A border that gets another color where it stands is right wherever something else has a part in the picture: as
    right as when all is drawn again."""
    wrong = []
    stage.ipc('config', 'zoom.max', 8)
    stage.ipc('config', '-m', 'HEADLESS-1', 'underscan.left', 32)
    stage.do('open a; rest')
    x = stage.at('a', 0, 0)[0] + 1
    if x != 53:
        wrong.append(f'the border starts at {x - 1}, not 52')

    def glass(what, place, color):
        stage.until(lambda: stage.shown('HEADLESS-1', *(round(v) - 1 for v in place), 2, 2) == color, lambda: f'{what}: {color}, not ' +
                    stage.shown('HEADLESS-1', *(round(v) - 1 for v in place), 2, 2))
    for what, steps, place in [
            ('underscan', '', (x + 1, 300)),
            ('zoom', 'ipc monitor HEADLESS-1 --zoom 4', ((x + 1) * 4, 300)),
            ('tilt', 'ipc monitor HEADLESS-1 --zoom off; ipc config -m HEADLESS-1 tilt 5',
             (640 + (x + 1 - 640) * math.cos(math.radians(5)), 360 + (x + 1 - 640) * math.sin(math.radians(5))))]:
        stage.move(0, 0)
        stage.do(steps)
        for color in GREEN, WHITE, RED:
            stage.ipc('config', 'focused_border_color', color)
            glass(what, place, color.strip('#').lower())
    stage.do('ipc config -m HEADLESS-1 tilt 0; ipc config -m HEADLESS-1 underscan.left 0; ipc config blur.enabled true; ipc config focused_border_color #FF0000,#FF0000; rest')

    def pictures(what, count):
        """While the border has one color after the other, and then with all drawn again."""
        for color in ('#00FF00,#0000FF', '#FFFFFF', '#FF00FF,#FFFF00,90deg')[:count]:
            stage.ipc('config', 'unfocused_border_color', color)
            stage.still()
            quick = stage.capture('HEADLESS-1')
            stage.do('ipc monitor HEADLESS-1 --scale 2; ipc monitor HEADLESS-1 --scale 1; rest; still')
            whole = stage.capture('HEADLESS-1')
            off = sum(not near(quick[2][i:i + 3], whole[2][i:i + 3], 2) for i in range(0, len(whole[2]), 3)) if quick != whole else 0
            if off:
                wrong.append(f'{what}, {color}: {off} pixels are old')
            yield quick
    for how, options in [('covers', 'private=false'), ('blurs', 'opacity=0.5 blur=on'), ('blurs the background', 'opacity=0.5 blur=on blur_xray=on'),
                         ('is left out', 'private=hide'), ('is black', 'private=black')]:
        stage.do(f'ipc rule -a b state=floating size=304x200 position=8,100 {options}; open b; rest; still')
        seen = list(pictures(f'the window above {how}', 3))
        got = [pixel(frame, 21, y) for frame in seen for y in (200, 500)]  # below the other window, and beside it
        want = [(0, 255, 0), (0, 255, 0), (255, 255, 255), (255, 255, 255)]
        if how == 'is left out' and got[:4] != want:
            wrong.append(f'the picture without the window above has {got}')
        if got[1] != want[1] or got[3] != want[3]:
            wrong.append(f'{how}: beside the window it is {got}')
        stage.do('b: close b; ipc rule -r all')
        stage.until(lambda: 'b' not in stage.windows(), 'b to close')
    return wrong


class Colors(Stage):
    border = 4
    recorder = None

    def record(self, what, monitor='HEADLESS-1'):
        """wlr: `monitor` with wlr-screencopy. Else a monitor or a window, with ext-image-copy-capture."""
        if what == 'wlr':
            self.recorder = subprocess.Popen([os.environ['SCREENCOPY_CLIENT_BIN'], monitor, '--damage', '--frames', '100000', '0'],
                                             env=self.env, stdout=subprocess.DEVNULL)
        else:
            self.recorder = self.client()
            self.recorder('capture', what)

    def record_end(self):
        self.recorder.kill()

    def pictures(self):
        """With both protocols, and no patch of the stream has a recording."""
        stream, seen = Stream(self), []
        for _ in range(2):
            self.capture('HEADLESS-1')
            self.look('HEADLESS-1', 100, 100, 10, 10)
            self.do('node a -g sticky=on; node a -g sticky=off')
            while stream.windows is None or stream.revision < self.state().revision:
                stream.apply()
                seen += [w['recording'] for w in stream.windows.values()]
        stream.close()
        assert seen and not any(seen), seen

    def unset(self, key):
        self.ipc('config', key, '')

    def battery(self, status):
        supply = self.path/'power/BAT0'
        supply.mkdir(parents=True, exist_ok=True)
        (supply/'type').write_text('Battery\n')
        (supply/'status').write_text(status + '\n')

    def idle_after(self, ms):
        init = self.path/'config/shale/init.lua'
        init.write_text(f'{init.read_text()}config{{["border.turn_ms"] = 2000, focused_border_color = "#FF0000,#0000FF"}} '
                        f'idle({{{{timeout_ms = {ms}, action = "true"}}}})')
        self.signal(signal.SIGUSR1)

    def lock(self):
        locker = self.client()
        locker('lock')
        self.wait(lambda: locker.take('locked'), 'the lock')


stage = Colors(CONFIG, args=['-d'] if sys.argv[1] == 'answers' else [])
stage.env['SHALE_POWER_SUPPLY_DIR'] = str(stage.path/'power')
stage.env['FAKE_SESSION'] = '1'
stage.battery('Full')
stage.watch_glass()
with stage:
    stage.move(1900, 600)
    stage.ipc('monitor', '-f', 'HEADLESS-1')
    problems = {'gradient': gradient, 'states': states, 'fade': fade, 'dim': dim, 'turn': turn, 'places': places, 'shown': shown_states, 'unplugged': unplugged, 'answers': answers,
                'battery': lambda stage: turn(stage, True)}[sys.argv[1]](stage)
    assert not problems, '\n'.join(problems)
