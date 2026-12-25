#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""shale-4cn, shale-u6x, shale-a84m: a window that changes its box in a fade still ends the fade, visible or
hidden, and at its new box. So does one that leaves the scratchpad while it still comes in."""
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import pixel  # noqa: E402
from stage import Stage  # noqa: E402

# Slow and linear: the change comes in the fade. A run that misses it runs again, four times as slow. The geometry
# too: the client takes its size after the open, and a fade goes on in the time of the resize.
SLOW = 'duration_ms=4000, curve="linear"'
FADE = f'profile("test", {{open={{{SLOW}}}, hide={{{SLOW}}}, geometry={{{SLOW}}}}})'
# It is past the half in about a second and stands near 0.9 for ten minutes.
STANDS = 'duration_ms=600000, curve="cubic-bezier(0, 1.7, 0, 0.5)"'
SLIDE = f'profile("test", {{open={{{STANDS}, offset_dx=60, tracks={{"opacity", "scale", "offset"}}}}, geometry={{duration_ms=0}}}})'
NONE = 'profile("test", {open={duration_ms=0}, show={duration_ms=0}, hide={duration_ms=0}, geometry={duration_ms=0}})'
PLACE = f'profile("test", {{open={{duration_ms=0}}, show={{duration_ms=200}}, hide={{{SLOW}}}, geometry={{{SLOW}}}}})'
FULLSCREEN, BACK, MOVE = 'node w -t fullscreen', 'ipc subspace -f 1', 'node w -v 20 0'
GREY, BLACK = (128, 128, 128), (0, 0, 0)
# name: profile, state of the window, change in the open fade, changes after a switch of the subspace
# (None waits for the end of the hide), the subspace that then has the window (it is visible only on
# the one on screen)
CASES = {
    'tiled': (FADE, 'tiled', 'ipc monitor HEADLESS-1 --scale 2', [], None),
    'gap': (SLIDE, 'tiled', 'ipc config window_gap 200', [], None),
    'floating': (FADE, 'floating', MOVE, [MOVE, MOVE], '1'),
    'sent': (FADE, 'tiled', None, ['node w -w 2'], '2'),
    'floating, sent': (FADE, 'floating', None, ['node w -w 2'], '2'),
    'floating, no animation': (NONE, 'floating', None, [MOVE], '1'),
    'fullscreen': (FADE, 'floating', FULLSCREEN, ['node w -t floating'], '1'),
    'fullscreen in the hide, back': (PLACE, 'floating', None, [FULLSCREEN, BACK], '1'),
    'fullscreen, hidden, back': (PLACE, 'floating', None, [BACK, FULLSCREEN, 'ipc subspace -f 2', None, BACK], '1'),
}


class Missed(Exception):
    """The fade was over before the test looked: nothing is known about shale."""


def in_fade(color):
    if color == GREY[0]:
        raise Missed


def run(slower, name, profile, state, change, late, owner):
    config = (f'{profile.replace("=4000", f"={4000 * slower}")}\nconfig("animation.profile", "test")\nconfig("xwayland.enabled", "false")\n'
              f'rule("*", {{state = "{state}"}})\n')
    with Stage(config, WLR_HEADLESS_OUTPUTS='1') as stage:
        def shown():
            """The color in the center of the window and 10 px left of it."""
            box = stage.windows()['w']['box']
            frame = stage.capture()
            scale = frame[0] / stage.width
            y = int((box['y'] + box['height'] / 2) * scale)
            return [pixel(frame, int(x * scale), y) for x in (box['x'] + box['width'] / 2, max(box['x'] - 10, 0))]

        def around():
            """The colors across both edges of the content in a fullscreen window."""
            frame = stage.capture()
            return [pixel(frame, 640 + d, 360 + d) for d in (-85, -65, 65, 85)]

        def seen(condition, what):
            """The first picture with it."""
            found = []
            stage.until(lambda: found.append(shown()) or condition(found[-1]), lambda: f'{what}, last {found[-1]}')
            return found[-1]

        stage.move(1279, 719)
        client = stage.start('w')
        client('open', 'w')
        client('size', 'w', '200', '150')  # and it keeps that
        client('freeze', 'w')
        if change:
            in_fade(seen(lambda colors: colors[0][1], 'the fade')[0][1])
            stage.do(change)
            stage.width = next(iter(stage.state().monitors.values()))['box']['width']
            if name == 'gap':
                inside, left = seen(lambda colors: colors[0][1] > GREY[1] / 2, 'half of the fade')
                assert inside != GREY, f'the fade was over before the picture, {inside} {left}'
                assert left == BLACK, f'drawn at the old box in the fade, {inside} {left}'
                return  # the other cases wait for the end of a fade
        seen(lambda colors: colors[0] == GREY, 'full opacity')
        if not late:
            return
        stage.ipc('subspace', '-f', '2')
        if profile != NONE:
            in_fade(seen(lambda colors: colors[0] != GREY, 'the hide')[0][1] or GREY[0])
        for command in late:
            if command:
                stage.do(command)
            else:
                stage.until(lambda: not any(stage.capture()[2][:-3 * 1280 * 40]), 'the end of the hide')  # the cursor is below
        color = GREY if owner == '2' or BACK in late else BLACK
        seen(lambda colors: colors[0] == color, f'{color} on {owner}')
        if BACK in late:  # the client draws 200x150, which stays in the center of the window
            stage.until(lambda: around() == [BLACK, color, color, BLACK], lambda: f'the new box, last {around()}')
        assert stage.windows()['w']['subspace']['name'] == owner, stage.windows()['w']


def result(name):
    for slower in 1, 4:
        try:
            return run(slower, name, *CASES[name])
        except Missed:
            continue
        except AssertionError as error:
            return f'{name}: {error}'
    return f'{name}: the fade was over before the change, also in 16 s'


def leaves_scratchpad(geometry, before):
    """before: it was a tile already, and comes back to the same place."""
    config = (f'profile("test", {{show={{duration_ms=1000}}, hide={{duration_ms=0}}, geometry={{duration_ms={geometry}}}}})\n'
              'config("animation.profile", "test")\nconfig("xwayland.enabled", "false")\nrule("w", {state = "scratch"})\n')
    with Stage(config, WLR_HEADLESS_OUTPUTS='1') as stage:
        stage.move(1279, 719)
        client = stage.start('w')
        client('open', 'w')
        client('sync')
        out = 'ipc scratchpad toggle w; ipc scratchpad move'
        stage.do(f'{out}; ipc scratchpad move; {out}' if before else out)
        box, found = stage.windows()['w']['box'], []

        def corners():
            frame = stage.capture()
            found.append([pixel(frame, x, y) for x in (box['x'] + 20, box['x'] + box['width'] - 20)
                          for y in (box['y'] + 20, box['y'] + box['height'] - 20)])
            return found[-1] == [GREY] * 4
        assert box['width'] > 1000, box
        try:
            stage.until(corners, lambda: f'not drawn in its tile {box}, last {found[-1]}')
        except AssertionError as error:
            return f'out of the scratchpad, geometry {geometry} ms, a tile before: {before}: {error}'


with ThreadPoolExecutor() as pool:
    scratch = [pool.submit(leaves_scratchpad, geometry, before) for geometry in (0, 200) for before in (False, True)]
    failed = [error for error in [*pool.map(result, CASES), *(row.result() for row in scratch)] if error]
assert not failed, '\n'.join(failed)
