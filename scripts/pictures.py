#!/usr/bin/env python3
"""Pictures of each effect at five scales, to compare two builds or two renderers. A report, not a gate.

pictures.py BUILD_DIR FOLDER: draws them into FOLDER, one PNG for each effect and scale
pictures.py --compare FOLDER FOLDER: how many pixels differ, by how much, and where"""
import json
import os
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image, ImageChops

from bench import EFFECTS
from session import Session

# Whole logical pixels at each scale, so grim resizes nothing, and whole blocks of 4x4 (docs/known-issues.md).
WIDTH, HEIGHT = 2520, 1260
SCALES = 1, 1.25, 1.5, 1.75, 2
PRIVATE, MIRROR = 'private window, ', 'mirror'  # the first is what a client gets, the other is what the monitor shows
PICTURES = EFFECTS | {PRIVATE + name: EFFECTS[name] for name in ('opacity, cached blur', 'opacity, live blur', 'usual profile')} | {
    MIRROR: EFFECTS['usual profile']}
COLORS = {'focused_border_color': '#FF4040', 'normal_border_color': '#40A0FF'}


def draw(name, scale, folder):
    """Eight tiles with gaps, a floating window over some of them, and one more over that. Their places are odd numbers, so
    their edges lie between two pixels at a scale such as 1.25."""
    options = {**PICTURES[name], **COLORS, 'window_gap': 21, 'xwayland.enabled': False}
    if 'opacity.default' in options:
        options['opacity.default'] = .5  # more of the blur comes through
    config = ''.join(f'config("{key}", {json.dumps(value)})\n' for key, value in options.items())
    config += 'rule("*", {blur = true})\n'
    config += 'rule("over", {capture = false})\n' if name.startswith(PRIVATE) else ''
    edges = 2 * options['border_width']  # the client draws a width in steps of 8
    for window, part, x, y in ('top', .55, 31, 35), ('over', .3, 211, 133):
        width, height = (int(side / scale * part) // 8 * 8 + edges for side in (WIDTH, HEIGHT))
        config += f'rule("{window}", {{state = "floating", size = "{width}x{height}", position = "{x},{y}"}})\n'
    # Each frame is a whole one: live blur depends a little on the parts that were drawn before.
    with tempfile.TemporaryDirectory() as shown, Session(
            config, WLR_HEADLESS_OUTPUTS='2' if name == MIRROR else '1', SHALE_CHECK_MODEL='0', WLR_SCENE_DEBUG_DAMAGE='rerender', MONITOR_MEMORY=shown,
            LD_PRELOAD=os.environ['MONITOR_MEMORY_SO']) as session:
        session.ipc('monitor', 'HEADLESS-1', '--mode', f'{WIDTH}x{HEIGHT}@60', '--scale', str(scale))
        assert next(iter(session.state().monitors.values()))['scale'] == scale
        if name == MIRROR:
            session.ipc('monitor', 'HEADLESS-2', '--mode', f'{WIDTH}x{HEIGHT}@60', '--mirror', 'HEADLESS-1')
        client = session.client()
        names = [f'w{i}' for i in range(8)] + ['top', 'over']
        for window in names:
            client('open', window)

        def windows():
            return {w['app_id']: w for w in session.state().listed()}
        session.wait(lambda: len(windows()) == len(names), 'the windows')
        client('blink', 'w0')  # a white cursor
        session.ipc('node', windows()['w0']['id'], '-f')
        frames = None
        while frames != (frames := session.query('--perf')['frames_rendered']):  # until nothing draws
            time.sleep(.5)
        picture = folder/f'{name.replace(", ", "-").replace(" ", "-")}-{scale}.png'
        if name == MIRROR:  # no client can ask for it
            path, *numbers = (Path(shown)/'HEADLESS-2').read_text().split()
            offset, stride, width, height = map(int, numbers)
            with open(path, 'rb') as memory:
                pixels = os.pread(memory.fileno(), stride * height, offset)
            Image.frombytes('RGB', (width, height), pixels, 'raw', 'BGRX', stride).save(picture)
        else:
            subprocess.run(['grim', '-o', 'HEADLESS-1', picture], env=session.env, check=True, timeout=30)
    with Image.open(picture) as image:
        assert image.size == (WIDTH, HEIGHT), image.size


def compare(before, after):
    names = [{path.name for path in folder.glob('*.png')} for folder in (before, after)]
    assert names[0] and names[0] == names[1], f'not the same pictures: {names[0] ^ names[1]}'
    print('| Picture | Pixels that differ | Largest difference | Where |\n|---|---|---|---|')
    for name in sorted(names[0]):
        with Image.open(before/name) as a, Image.open(after/name) as b:
            red, green, blue = ImageChops.difference(a.convert('RGB'), b.convert('RGB')).split()
        difference = ImageChops.lighter(ImageChops.lighter(red, green), blue)
        print(f'| {name} | {WIDTH * HEIGHT - difference.histogram()[0]} | {difference.getextrema()[1]} | {difference.getbbox() or ""} |')


def main():
    if sys.argv[1] == '--compare':
        compare(*map(Path, sys.argv[2:4]))
        return
    build, folder = (Path(arg).resolve() for arg in sys.argv[1:3])
    folder.mkdir(parents=True, exist_ok=True)
    os.environ |= {'SHALE_BIN': str(build/'src/shale'), 'WAYLAND_CLIENT_BIN': str(build/'test/wayland_test_client'),
                   'MONITOR_MEMORY_SO': str(build/'test/libmonitor_memory.so')}
    with ThreadPoolExecutor(8) as pool:
        for drawn in [pool.submit(draw, name, scale, folder) for name in PICTURES for scale in SCALES]:
            drawn.result()


if __name__ == '__main__':
    main()
