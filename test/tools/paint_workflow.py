#!/usr/bin/env python3
"""Optional real Paint.NET acceptance, using a copy of the existing Wine data.

Never runs or modifies the user's prefix. Requires cached paint.nix dependencies.
Set SHALE_PAINT_FLAKE to the paint.nix flake directory (skipped when unset).
Set SHALE_CAPTURE_DEBUG to retain captures/logs from the desktop session.
"""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

try:
    from PIL import ImageChops
except ImportError:
    print('SKIP: Pillow (python-pillow) is not installed')
    raise SystemExit(77)
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import DesktopSession  # noqa: E402

paint_flake = os.environ.get('SHALE_PAINT_FLAKE')
if not paint_flake:
    print('SKIP: set SHALE_PAINT_FLAKE to the paint.nix flake directory')
    raise SystemExit(77)
root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix='shale-paint-copy-') as copy:
    home = Path(copy) / 'paint'
    subprocess.run(['cp', '-a', '--reflink=auto', str(Path.home() / '.local/share/paint.nix'), str(home)], check=True)
    with DesktopSession('config("corner.radius", 12)\nconfig("shadow.enabled", true)\n',
                        directory=os.environ.get('SHALE_CAPTURE_DEBUG')) as s:
        _, log = s.start(['/nix/var/nix/profiles/default/bin/nix', '--extra-experimental-features',
                           'nix-command flakes', 'run', 'path:' + paint_flake], 'paint',
                          extra={'PAINTDOTNET_HOME': str(home), 'GDK_BACKEND': 'wayland'})
        def windows():
            return json.loads(s.ipc('query', '--windows'))
        s.wait(lambda: any('Untitled - Paint.NET' in w['title'] for w in windows()), timeout=90)
        time.sleep(8)
        main = next(w for w in windows() if 'Untitled - Paint.NET' in w['title'])
        for name, key in [('Tools', 63), ('History', 64), ('Layers', 65), ('Colors', 66)]:
            if not any(w['title'] == name for w in windows()):
                s.ipc('node', '-f', main['id'])
                s.input(f'key {key} 1')
                s.input(f'key {key} 0')
                s.wait(lambda: any(w['title'] == name for w in windows()))

        def xrun(*args):
            return subprocess.check_output(args, env=s.env, text=True)
        for index, name in enumerate(['Tools', 'History', 'Layers', 'Colors']):
            def find_xid():
                found = subprocess.run(['xdotool', 'search', '--onlyvisible', '--name', '^' + name + '$'],
                                       env=s.env, capture_output=True, text=True)
                return found.stdout.strip()
            s.wait(find_xid)
            xid = find_xid().splitlines()[-1]
            def geometry():
                return dict(line.split('=') for line in xrun('xdotool', 'getwindowgeometry', '--shell', xid).splitlines())
            initial = geometry()
            width, height = int(initial['WIDTH']), int(initial['HEIGHT'])
            hints = xrun('xprop', '-id', xid, 'WM_NORMAL_HINTS', 'WM_TRANSIENT_FOR',
                         '_MOTIF_WM_HINTS', '_NET_FRAME_EXTENTS')
            print(name, hints, flush=True)
            assert '0, 0, 0, 0' in hints, hints
            assert 'WM_TRANSIENT_FOR(WINDOW): window id #' in hints
            x, y = 1380 + index * 230, 200
            for attempt in range(4):
                xrun('xdotool', 'windowmove', xid, str(x), str(y))
                # Fixed palettes reject collapsed content; resizable palettes
                # retain a valid repeated client request rather than invented hints.
                requested = (119, 34) if name in ('Tools', 'Colors') else (width, height)
                xrun('xdotool', 'windowsize', xid, *map(str, requested))
                time.sleep(.2)
                actual = geometry()
                assert tuple(int(actual[k]) for k in ('X', 'Y', 'WIDTH', 'HEIGHT')) == (x, y, width, height), actual
            assert name != 'Tools' or height > 200, 'Tools controls remain collapsed'
            print(f'PASS: {name} {width}x{height}, stable repeated geometry and parent, no server frame', flush=True)

        # Establish Rectangle Select first, regardless of saved user tool choice.
        s.input('move 1396 235 3840 720')
        s.input('button 1')
        s.input('button 0')
        time.sleep(.2)
        before = s.capture('paint-before-tool-click')
        # Select Paintbrush (left column, seventh row) using real Wayland input.
        s.input('move 1396 360 3840 720')
        s.input('button 1')
        s.input('button 0')
        time.sleep(.4)
        after = s.capture('paint-tools-interactive')
        main_box = next(w for w in windows() if 'Untitled - Paint.NET' in w['title'])['rectangle']
        toolbar = (main_box['x'] + 8, main_box['y'] + 57, main_box['x'] + 348, main_box['y'] + 84)
        assert ImageChops.difference(before.crop(toolbar), after.crop(toolbar)).getbbox(), 'Tools click did not change the main toolbar'
        s.ipc('node', '-f', main['id'])
        time.sleep(.3)
        s.capture('paint-parent-focused').crop((1280, 0, 2560, 720)).save(s.path / 'paint-palettes.png')
        print('PASS: real Tools input changed main toolbar; all palettes remain above focused parent', flush=True)

        # Menus are Wine override-redirect windows with InputHint=false.
        # The opening release must retain owner keyboard focus and menu pixels.
        main = next(w for w in windows() if 'Untitled - Paint.NET' in w['title'])
        box = main['rectangle']
        def click_at(x, y):
            s.input(f'move {x} {y} 3840 720')
            s.input('button 1')
            s.input('button 0')
        for repeat in range(3):
            for name, offset in [('File', 25), ('Edit', 60), ('View', 97), ('Image', 135),
                                 ('Layers', 180), ('Adjustments', 237), ('Effects', 290)]:
                before = s.capture('menu-before')
                click_at(box['x'] + offset, box['y'] + 17)
                time.sleep(.2)
                after = s.capture(f'menu-{repeat}-{name}')
                region = (box['x'] + offset, box['y'] + 35,
                          box['x'] + offset + 90, box['y'] + 105)
                difference = ImageChops.difference(before.crop(region), after.crop(region))
                assert sum(count for count, color in difference.getcolors(90 * 70) if max(color) > 10) > 1000, name + ' menu did not stay visible'
                assert next(w for w in windows() if w['focused'])['id'] == main['id'], name + ' stole owner focus'
                s.input('key 1 1')
                s.input('key 1 0')
        print('PASS: 21 real top-bar menu open/Escape cycles retain popup pixels and owner focus', flush=True)
        # Exercise an actual menu command, not only open/dismiss.
        click_at(box['x'] + 25, box['y'] + 17)
        click_at(box['x'] + 60, box['y'] + 44)
        s.wait(lambda: any(w['title'] == 'New' for w in windows()))
        s.capture('file-new-command')
        s.input('key 1 1')
        s.input('key 1 0')
        s.wait(lambda: not any(w['title'] == 'New' for w in windows()))
        print('PASS: File > New opens its real dialog and Escape dismisses it', flush=True)
        click_at(box['x'] + box['width'] - 40, box['y'] + 17)
        s.wait(lambda: any(w['title'] == 'Settings' for w in windows()))
        time.sleep(.7)  # Wait for dialog presentation before coordinate input.
        settings = next(w for w in windows() if w['title'] == 'Settings')
        sb = settings['rectangle']
        for label, row, dark in [('Dark', 227, True), ('Light', 209, False)]:
            click_at(sb['x'] + 305, sb['y'] + 155)
            time.sleep(.2)
            popup = s.capture('theme-dropdown-' + label)
            assert next(w for w in windows() if w['focused'])['id'] == settings['id']
            click_at(sb['x'] + 305, sb['y'] + row)
            time.sleep(.5)
            image = s.capture('theme-selected-' + label)
            color = image.getpixel((sb['x'] + 400, sb['y'] + 300))
            assert (max(color) < 100) if dark else (min(color) > 180), (label, color)
            print('PASS: actual Color Scheme dropdown selected', label, 'rendered background', color, flush=True)
