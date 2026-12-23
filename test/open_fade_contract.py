#!/usr/bin/env python3
"""shale-4cn, shale-u6x: a window that changes its box in a fade still ends the fade, visible or
hidden, and at its new box."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import subprocess
import tempfile
from desktop_session import capture, headless_env, pixel, start_shale, wait_until, write_config

# Slow and linear: the change comes in the fade. A run that misses it runs again, four times as slow.
SLOW = 'duration_ms=4000, curve="linear"'
FADE = f'profile("test", {{open={{{SLOW}}}, hide={{{SLOW}}}}})'
# It is past the half in about a second and stands near 0.9 for ten minutes.
STANDS = 'duration_ms=600000, curve="cubic-bezier(0, 1.7, 0, 0.5)"'
SLIDE = f'profile("test", {{open={{{STANDS}, offset_dx=60, tracks={{"opacity", "scale", "offset"}}}}, geometry={{duration_ms=0}}}})'
NONE = 'profile("test", {open={duration_ms=0}, show={duration_ms=0}, hide={duration_ms=0}, geometry={duration_ms=0}})'
PLACE = f'profile("test", {{open={{duration_ms=0}}, show={{duration_ms=200}}, hide={{{SLOW}}}, geometry={{{SLOW}}}}})'
FULLSCREEN = ['node', 'ID', '-t', 'fullscreen']
BACK = ['desktop', '-f', 'first']
MOVE = ['node', 'ID', '-v', '20', '0']
# name: profile, state of the window, change in the open fade, changes after a switch of the desktop
# (None waits for the end of the hide), the desktop that then has the window (it is visible only on
# the one on screen)
CASES = {
    'tiled': (FADE, 'tiled', ['monitor', 'HEADLESS-1', '--scale', '2'], [], None),
    'gap': (SLIDE, 'tiled', ['config', 'window_gap', '200'], [], None),
    'floating': (FADE, 'floating', MOVE, [MOVE, MOVE], 'first'),
    'sent': (FADE, 'tiled', None, [['node', 'ID', '-d', 'other']], 'other'),
    'floating, sent': (FADE, 'floating', None, [['node', 'ID', '-d', 'other']], 'other'),
    'floating, no animation': (NONE, 'floating', None, [MOVE], 'first'),
    'fullscreen': (FADE, 'floating', FULLSCREEN, [['node', 'ID', '-t', 'floating']], 'first'),
    'fullscreen in the hide, back': (PLACE, 'floating', None, [FULLSCREEN, BACK], 'first'),
    'fullscreen, hidden, back': (PLACE, 'floating', None, [BACK, FULLSCREEN, ['desktop', '-f', 'other'], None, BACK], 'first'),
}


class Missed(Exception):
    """The fade was over before the test looked: nothing is known about shale."""


def in_fade(color):
    if color == 255:
        raise Missed


def run(slower, name, profile, state, change, late, owner):
    wait = 10 * slower
    with tempfile.TemporaryDirectory(prefix='shale-fade-') as runtime:
        env = headless_env(runtime, WLR_HEADLESS_OUTPUTS='1', SHALE_HEADLESS_COLOR='00ff00')
        write_config(env, f'{profile.replace("=4000", f"={4000 * slower}")}\nconfig("animation.profile", "test")\nconfig("xwayland.enabled", "false")\nrule("*", {{state="{state}"}})\n')
        server = start_shale(env, Path(runtime, 'shale.log'))
        client = None
        try:
            def shalec(*args):
                return subprocess.check_output([env['SHALEC_BIN'], *args], env=env)

            def window():
                return json.loads(shalec('query', '--windows'))[0]

            def shown():
                """The color in the center of the window and 10 px left of it."""
                box = window()['rectangle']
                frame = capture(env)
                scale = frame[0] / json.loads(shalec('query', '-M', '--json'))[0]['rectangle']['width']
                y = int((box['y'] + box['height'] / 2) * scale)
                return [pixel(frame, int(x * scale), y) for x in (box['x'] + box['width'] / 2, max(box['x'] - 10, 0))]

            def around():
                """The colors across both edges of the content in a fullscreen window."""
                frame = capture(env)
                return [pixel(frame, 640 + d, 360 + d) for d in (-60, -40, 40, 60)]

            def act(command):
                shalec(*(str(window()['id']) if arg == 'ID' else arg for arg in command))

            shalec('desktop', '-n', 'first')
            client = subprocess.Popen([env['HEADLESS_CLIENT_BIN']], env=env, stdin=subprocess.PIPE,
                                      stdout=subprocess.DEVNULL)
            wait_until(lambda: json.loads(shalec('query', '--windows')), desc='the window')
            if change:
                in_fade(wait_until(lambda: shown()[0][1], desc='the fade'))
                act(change)
                if name == 'gap':
                    inside, left = wait_until(lambda: (now := shown())[0][1] > 128 and now, desc='half of the fade')
                    assert inside[1] < 255, f'the fade was over before the picture, {inside} {left}'
                    assert left == (0, 0, 0), f'drawn at the old box in the fade, {inside} {left}'
                    return  # the other cases wait for the end of a fade
            wait_until(lambda: shown()[0] == (0, 255, 0), wait, lambda: f'full opacity, last {shown()}')
            if not late:
                return
            shalec('monitor', 'HEADLESS-1', '-a', 'other')
            shalec('desktop', '-f', 'other')
            if profile != NONE:
                in_fade(wait_until(lambda: 255 - shown()[0][1], desc='the hide'))
            for command in late:
                if command:
                    act(command)
                else:
                    wait_until(lambda: (colors := capture(env)[2])[::3] == colors[1::3], wait, 'the end of the hide')  # only the white cursor is left
            color = (0, 255, 0) if owner == 'other' or BACK in late else (0, 0, 0)
            wait_until(lambda: shown()[0] == color, wait, lambda: f'{color} on {owner}, last {shown()}')
            if BACK in late:  # the client draws 100x100, which stays in the center of the window
                wait_until(lambda: around() == [(0, 0, 0), color, color, (0, 0, 0)], 3, lambda: f'the new box, last {around()}')
            assert window()['desktop']['name'] == owner, window()['desktop']
        finally:
            if client:
                client.kill()
                client.wait()
            server.terminate()
            server.wait(10)


def result(name):
    for slower in 1, 4:
        try:
            return run(slower, name, *CASES[name])
        except Missed:
            continue
        except AssertionError as error:
            return f'{name}: {error}'
    return f'{name}: the fade was over before the change, also in 16 s'


with ThreadPoolExecutor() as pool:
    failed = [error for error in pool.map(result, CASES) if error]
assert not failed, '\n'.join(failed)
print('open fade OK')
