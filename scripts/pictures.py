#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Pictures of each effect at five scales, to compare two builds or two renderers. A report, not a gate.

pictures.py BUILD_DIR FOLDER: draws them into FOLDER, one PNG for each effect and scale
pictures.py --turned BUILD_DIR FOLDER: the same on a monitor that is turned and flipped, with and without underscan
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
LOOK = {'focused_border_color': '#FF4040', 'unfocused_border_color': '#40A0FF',
        'blur.noise': 0}  # each renderer has its own grain, and test_fx checks it


def background(client):
    """Something below the windows for the kept blur of the background: grey, two edges of a bar, and a white spot. Without it all
    is black, and the blur makes black of that whatever it does."""
    client('layer', 'paper', 'background', '0')
    client('layer', 'edges', 'bottom', '200', 'bar')
    client('blink', 'paper')


def shown_on(folder, monitor):
    """What the monitor shows, as it is in its buffer: no client can ask for that."""
    path, *numbers = (Path(folder)/monitor).read_text().split()
    offset, stride, width, height = map(int, numbers)
    with open(path, 'rb') as memory:
        pixels = os.pread(memory.fileno(), stride * height, offset)
    return Image.frombytes('RGB', (width, height), pixels, 'raw', 'BGRX', stride)


def draw(name, scale, folder):
    """Eight tiles with gaps, a floating window over some of them, and one more over that. Their places are odd numbers, so
    their edges lie between two pixels at a scale such as 1.25."""
    options = {**PICTURES[name], **LOOK, 'outer_gap': 21, 'xwayland.enabled': False}
    if 'opacity.default' in options:
        options['opacity.default'] = .5  # more of the blur comes through
    config = ''.join(f'config("{key}", {json.dumps(value)})\n' for key, value in options.items())
    config += 'rule("edges", {blur = false}) rule("*", {blur = true})\n'
    config += 'rule("over", {private = "hide"})\n' if name.startswith(PRIVATE) else ''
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
        background(client)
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
            shown_on(shown, 'HEADLESS-2').save(picture)
        else:
            subprocess.run(['grim', '-o', 'HEADLESS-1', picture], env=session.env, check=True, timeout=30)
    with Image.open(picture) as image:
        assert image.size == (WIDTH, HEIGHT), image.size


TRANSFORMS = 'normal', '90', '180', '270', 'flipped', 'flipped-90', 'flipped-180', 'flipped-270'
UNDERSCAN = dict(top=40, right=10, bottom=24, left=0)
TURNED_MODE = '1260x840@60'  # whole logical pixels and blocks of 4x4 on both sides, at both scales
USUAL = EFFECTS['usual profile']
# The effects, and what the scene has beside them.
TURNED = {name: (EFFECTS[name], None) for name in (
    'border', 'corners', 'shadow', 'dim', 'opacity, cached blur', 'opacity, live blur', 'usual profile')} | {
    'fullscreen': (USUAL, 'fullscreen'), 'maximized': (USUAL, 'maximized'), 'private window': (USUAL, 'private'), 'zoom 2': (USUAL, 'zoom'),
    'mirror of a turned monitor': (USUAL, 'source'), 'turned mirror': (USUAL, 'target')}


def draw_turned(name, folder):
    """Four tiles and two floating windows. One session goes through all places of the monitor."""
    effects, extra = TURNED[name]
    options = {**effects, **LOOK, 'outer_gap': 21, 'xwayland.enabled': False, 'zoom.max': 8}
    if 'opacity.default' in options:
        options['opacity.default'] = .5
    config = ''.join(f'config("{key}", {json.dumps(value)})\n' for key, value in options.items())
    config += 'rule("edges", {blur = false}) rule("*", {blur = true})\n' + ('rule("over", {private = "hide"})\n' if extra == 'private' else '')
    for window, size, place in ('top', '400x300', '31,65'), ('over', '240x200', '151,133'):
        config += f'rule("{window}", {{state = "floating", size = "{size}", position = "{place}"}})\n'
    mirror = extra in ('source', 'target')
    with tempfile.TemporaryDirectory() as shown, Session(
            config, WLR_HEADLESS_OUTPUTS='2' if mirror else '1', SHALE_CHECK_MODEL='0', WLR_SCENE_DEBUG_DAMAGE='rerender',
            MONITOR_MEMORY=shown, LD_PRELOAD=os.environ['MONITOR_MEMORY_SO']) as session:
        session.ipc('monitor', 'HEADLESS-1', '--mode', TURNED_MODE)
        if mirror:
            session.ipc('monitor', 'HEADLESS-2', '--mode', TURNED_MODE, '--mirror', 'HEADLESS-1')
        client = session.client()
        background(client)
        names = [f'w{i}' for i in range(4)] + ['top', 'over']
        for window in names:
            client('open', window)

        def windows():
            return {w['app_id']: w for w in session.state().listed()}
        session.wait(lambda: len(windows()) == len(names), 'the windows')
        client('blink', 'w0')
        session.ipc('node', windows()['w0']['id'], '-f')
        if extra == 'fullscreen':
            session.ipc('node', windows()['w0']['id'], '-t', extra)
        if extra == 'maximized':
            size = windows()['top']['box']
            client('maximize', 'top')
            session.wait(lambda: windows()['top']['box'] != size, 'the maximized window')
        if extra == 'zoom':
            client('pointer', '300', '200', '1000', '1000')
            session.ipc('monitor', 'HEADLESS-1', '--zoom', '2')
        for margins in 0, 1:
            for side, size in UNDERSCAN.items():
                session.ipc('config', '-m', 'HEADLESS-1', f'underscan.{side}', str(size * margins))
            for scale in 1, 1.5:
                for transform in TRANSFORMS:
                    session.ipc('monitor', 'HEADLESS-2' if extra == 'target' else 'HEADLESS-1', '--transform', transform)
                    session.ipc('monitor', 'HEADLESS-1', '--scale', str(scale))
                    frames = None
                    while frames != (frames := session.query('--perf')['frames_rendered']):
                        time.sleep(.3)
                    picture = folder/f'{name.replace(", ", "-").replace(" ", "-")}-{transform}-{scale}{"-underscan" * margins}.png'
                    if extra == 'private':
                        subprocess.run(['grim', '-o', 'HEADLESS-1', picture], env=session.env, check=True, timeout=30)
                    else:
                        shown_on(shown, 'HEADLESS-2' if mirror else 'HEADLESS-1').save(picture)


def compare(before, after):
    names = [{path.name for path in folder.glob('*.png')} for folder in (before, after)]
    assert names[0] and names[0] == names[1], f'not the same pictures: {names[0] ^ names[1]}'
    print('| Picture | Pixels that differ | Largest difference | Where |\n|---|---|---|---|')
    for name in sorted(names[0]):
        with Image.open(before/name) as a, Image.open(after/name) as b:
            red, green, blue = ImageChops.difference(a.convert('RGB'), b.convert('RGB')).split()
        difference = ImageChops.lighter(ImageChops.lighter(red, green), blue)
        print(f'| {name} | {difference.width * difference.height - difference.histogram()[0]} | {difference.getextrema()[1]} | {difference.getbbox() or ""} |')


def main():
    if sys.argv[1] == '--compare':
        compare(*map(Path, sys.argv[2:4]))
        return
    turned = sys.argv[1] == '--turned'
    build, folder = (Path(arg).resolve() for arg in sys.argv[1 + turned:3 + turned])
    folder.mkdir(parents=True, exist_ok=True)
    os.environ |= {'SHALE_BIN': str(build/'src/shale'), 'WAYLAND_CLIENT_BIN': str(build/'test/wayland_test_client'),
                   'MONITOR_MEMORY_SO': str(build/'test/libmonitor_memory.so')}
    with ThreadPoolExecutor(13 if turned else 8) as pool:
        jobs = [(draw_turned, name) for name in TURNED if not sys.argv[4:] or name in sys.argv[4:]] if turned else [(draw, name, scale) for name in PICTURES for scale in SCALES]
        for drawn in [pool.submit(*job, folder) for job in jobs]:
            drawn.result()


if __name__ == '__main__':
    main()
