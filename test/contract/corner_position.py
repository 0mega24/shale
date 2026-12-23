#!/usr/bin/env python3
"""The four corners of a window are mirror images wherever they are on the monitor: border, content
and shadow, also on a GPU that has the position of a pixel in 16 bits (support/half_position.c)."""
import itertools
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import (
    capture,
    headless_env,
    pixel,
    start_shale,
    wait_until,
    write_config,
)

CONFIG = '''
config("window_gap", 18)
config("animation.profile", "none")
config("borderless_monocle", false)
config("gapless_monocle", false)
config("focused_border_color", "#FF0000")
config("shadow.enabled", true)
config("shadow.blur_sigma", 8)
config("shadow.color", "#00FF00")
'''
# The monitor size is even, or the software renderer crashes (docs/known-issues.md): underscan makes
# the window odd.
SCREENS = ('1920x1080', 1), ('2304x2160', 1), ('1920x1080', 1.5)
SHAPES = (28, 6), (14, 2), (9, 4)
OUTSIDE = 8  # px of shadow around the border that count too


def corner_difference(frame, box, reach):
    """The largest difference of a color between the top left corner and the others, for each of them."""
    left, top, right, bottom = box
    corners = {'nw': (left, 1, top, 1), 'ne': (right - 1, -1, top, 1),
               'sw': (left, 1, bottom - 1, -1), 'se': (right - 1, -1, bottom - 1, -1)}
    def colors(name):
        x, dx, y, dy = corners[name]
        return [c for j in range(-OUTSIDE, reach) for i in range(-OUTSIDE, reach)
                for c in pixel(frame, x + dx * i, y + dy * j)]
    want = colors('nw')
    assert max(want[0::3]) == max(want[2::3]) == 255 and max(want[1::3]) > 0, 'no border, content or shadow'
    return {name: max(abs(a - b) for a, b in zip(want, colors(name))) for name in ('ne', 'sw', 'se')}


failures = []
with tempfile.TemporaryDirectory(prefix='shale-corner-') as runtime:
    env = headless_env(runtime, WLR_HEADLESS_OUTPUTS='1', SHALE_HEADLESS_COLOR='0000ff',
                       SHALE_HEADLESS_BENCHMARK='1', SHALE_HEADLESS_BENCH_SIZE='2304x2160')
    write_config(env, CONFIG)
    server = start_shale(dict(env, LD_PRELOAD=os.environ['HALF_POSITION_SO']), Path(runtime, 'shale.log'))
    client = None
    try:
        def ipc(*args):
            return subprocess.check_output([env['SHALEC_BIN'], *args], env=env)
        client = subprocess.Popen([env['HEADLESS_CLIENT_BIN']], env=env, stdin=subprocess.PIPE,
                                  stdout=subprocess.DEVNULL)
        wait_until(lambda: json.loads(ipc('query', '--windows')), desc='the window')
        for mode, scale in SCREENS:
            ipc('monitor', 'HEADLESS-1', '--mode', mode)
            ipc('monitor', 'HEADLESS-1', '--scale', str(scale))
            for odd, (radius, border) in itertools.product((0, 1), SHAPES):
                ipc('config', 'underscan.bottom', str(odd))
                ipc('config', 'corner.radius', str(radius))
                ipc('config', 'border_width', str(border))
                last = {}

                def mirrored():
                    try:
                        frame = capture(env)
                    except subprocess.CalledProcessError:
                        return False  # the mode changed while grim asked
                    r = json.loads(ipc('query', '--windows'))[0]['rectangle']
                    box = [round(v * scale) for v in (r['x'], r['y'], r['x'] + r['width'], r['y'] + r['height'])]
                    if '{}x{}'.format(*frame[:2]) != mode or pixel(frame, box[0], box[1] + 99) != (255, 0, 0):
                        return False
                    last.update(corner_difference(frame, box, round((radius + border) * scale) + 2))
                    return max(last.values()) <= 2
                try:
                    wait_until(mirrored, 2, 'four equal corners')
                except AssertionError as e:
                    failures.append(f'{mode} scale {scale} odd {odd} radius {radius} border {border}: {last or e}')
    finally:
        if client:
            client.kill()
            client.wait()
        server.terminate()
        server.wait(10)
assert not failures, 'difference to the top left corner, of 255:\n' + '\n'.join(failures)
print('corner position OK')
