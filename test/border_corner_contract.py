#!/usr/bin/env python3
"""The window border keeps its width along the whole corner arc, on all four corners."""
import json
import math
import os
from pathlib import Path
import subprocess
import tempfile
from desktop_session import capture, headless_env, pixel, start_shale, wait_until, write_config

BORDER, RADIUS, GAP = 2, 14, 20
CONFIG = f'''
config("border_width", {BORDER})
config("corner.radius", {RADIUS})
config("window_gap", {GAP})
config("animation.profile", "none")
config("focused_border_color", "#FF0000")
config("normal_border_color", "#FF0000")
'''


def border_width_at(red, angle, radius):
    """Red coverage (0..1) summed along rays from the arc centre, averaged over 7 degrees."""
    def sample(x, y):
        i, j = math.floor(x - .5), math.floor(y - .5)
        fx, fy = x - .5 - i, y - .5 - j
        return ((red(i, j) * (1 - fx) + red(i + 1, j) * fx) * (1 - fy) +
                (red(i, j + 1) * (1 - fx) + red(i + 1, j + 1) * fx) * fy)
    rays = [math.radians(angle + d) for d in range(-3, 4)]
    steps = range(int((radius - 7) * 20), int((radius + 2) * 20))
    return sum(sample(radius - math.cos(a) * s / 20, radius - math.sin(a) * s / 20)
               for a in rays for s in steps) / 20 / len(rays)


failures = []
with tempfile.TemporaryDirectory(prefix='shale-corner-') as runtime:
    env = headless_env(runtime, WLR_HEADLESS_OUTPUTS='1', SHALE_HEADLESS_COLOR='0000ff',
                       SHALE_HEADLESS_BENCHMARK='1')
    write_config(env, CONFIG)
    server = start_shale(env, Path(runtime, 'shale.log'))
    client = None
    try:
        def windows():
            return json.loads(subprocess.check_output([env['SHALEC_BIN'], 'query', '--windows'], env=env))
        # The default 1920x1080 buffer is larger than the tile, so the content reaches every corner.
        client = subprocess.Popen([env['HEADLESS_CLIENT_BIN']], env=env, stdin=subprocess.PIPE,
                                  stdout=subprocess.DEVNULL)
        wait_until(windows, desc='the window')
        box = windows()[0]['rectangle']
        left, top = box['x'], box['y']
        right, bottom = left + box['width'] - 1, top + box['height'] - 1

        def painted():
            frame = capture(env)
            inside = pixel(frame, left + RADIUS, top + RADIUS)
            return frame if inside == (0, 0, 255) and pixel(frame, left, top + 60) == (255, 0, 0) else None
        frame = wait_until(painted, desc='the painted window')
        corners = {'nw': (left, 1, top, 1), 'ne': (right, -1, top, 1),
                   'se': (right, -1, bottom, -1), 'sw': (left, 1, bottom, -1)}
        for name, (x, dx, y, dy) in corners.items():
            for angle in range(5, 90, 10):
                width = border_width_at(lambda i, j: pixel(frame, x + dx * i, y + dy * j)[0] / 255,
                                        angle, RADIUS + BORDER)
                if abs(width - BORDER) > .1:
                    failures.append(f'{name} at {angle} degrees: {width:.2f} px, want {BORDER}')
    finally:
        if client:
            client.kill()
            client.wait()
        server.terminate()
        server.wait(10)
assert not failures, '\n'.join(failures)
print('border corner OK')
