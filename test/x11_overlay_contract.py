#!/usr/bin/env python3
"""Render and drag an override-redirect overlay across two of three outputs."""
import os
from pathlib import Path
import re
import select
import subprocess
import tempfile
import time
try:
    from PIL import Image
except ImportError:
    print('SKIP: Pillow (python-pillow) is not installed')
    raise SystemExit(77)

with tempfile.TemporaryDirectory(prefix='shale-overlay-regression-') as directory:
    env = dict(os.environ, XDG_RUNTIME_DIR=directory, XDG_CONFIG_HOME=directory,
               WAYLAND_DISPLAY='wayland-0', WLR_BACKENDS='headless',
               WLR_HEADLESS_OUTPUTS='3', WLR_RENDERER='gles2', WLR_LIBINPUT_NO_DEVICES='1')
    processes = []
    streams = []

    def start(args, name, pipe=False):
        output = open(Path(directory) / (name + '.log'), 'w')
        streams.append(output)
        p = subprocess.Popen(args, env=env, stdin=subprocess.PIPE if pipe else subprocess.DEVNULL,
                             stdout=subprocess.PIPE if pipe else output, stderr=output, text=True)
        processes.append(p)
        return p

    def wait(predicate):
        deadline = time.monotonic() + 10
        while not predicate():
            assert time.monotonic() < deadline
            assert compositor.poll() is None
            time.sleep(.02)

    def driver_line():
        assert select.select([driver.stdout], [], [], 5)[0]
        return driver.stdout.readline().strip()

    def command(text):
        driver.stdin.write(text + '\n')
        driver.stdin.flush()
        assert driver_line() == 'done ' + text
        time.sleep(.06)

    def green_pixels(label):
        time.sleep(.1)
        path = Path(directory) / (label + '.png')
        subprocess.run(['grim', str(path)], env=env, check=True, capture_output=True)
        with Image.open(path) as image:
            assert image.size == (3840, 720)
            return sum(color == (0, 255, 0) for color in image.convert('RGB').getdata())

    try:
        Path(directory, 'shale').mkdir()
        Path(directory, 'shale/init.lua').write_text('' if env.get('SHALE_OVERLAY_MENU') else 'rule("OverlayProbe", {focus=true})\n')
        compositor = start([env.get('SHALE_COMPOSITOR_OVERRIDE', env['SHALE_BIN'])], 'compositor')
        log = Path(directory) / 'compositor.log'
        wait(lambda: (Path(directory) / 'shale-socket').exists() and
             re.search(r'xwayland: DISPLAY=(:\d+)', log.read_text()))
        env['DISPLAY'] = re.search(r'xwayland: DISPLAY=(:\d+)', log.read_text())[1]
        overlay = start([env['OVERLAY_CLIENT_BIN']], 'overlay')
        overlay_log = Path(directory) / 'overlay.log'
        wait(lambda: 'ready' in overlay_log.read_text())
        driver = start([env['INPUT_DRIVER_BIN']], 'driver', pipe=True)
        assert driver_line() == 'ready'
        assert green_pixels('before') == 320 * 240
        command('key 30 1')
        command('key 30 0')
        wait(lambda: 'keyboard verified' in overlay_log.read_text())
        command('move 1230 80 3840 720')
        command('button 1')
        assert green_pixels('pressed') == 320 * 240
        command('move 1330 160 3840 720')
        command('button 0')
        wait(lambda: 'drag verified' in overlay_log.read_text())
        assert green_pixels('after') == 320 * 240
        # Wine reuses menu XIDs while Xwayland replaces their wl_surfaces.
        # Teardown may destroy the capture subtree before dissociate runs.
        for attempt in range(1, 13):
            command('key 57 1')
            command('key 57 0')
            wait(lambda: f'remapped {attempt}\n' in overlay_log.read_text())
            assert green_pixels(f'remapped-{attempt}') == 320 * 240
        command('key 30 1')
        command('key 30 0')
        assert overlay.poll() is None
        print('PASS: 76800 exact green pixels before, during and after real pointer drag; '
              'client-local press/release and motion verified across an output boundary')
    except BaseException:
        for path in Path(directory).glob('*.log'):
            print(path.name, path.read_text()[-2500:])
        raise
    finally:
        for p in reversed(processes):
            if p.poll() is None:
                p.terminate()
        for p in reversed(processes):
            try:
                p.wait(timeout=3)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()
        for stream in streams:
            stream.close()
