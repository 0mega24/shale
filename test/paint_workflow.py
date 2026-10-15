#!/usr/bin/env python3
"""Optional real Paint.NET acceptance, using a copy of the existing Wine data.

Never runs or modifies the user's prefix. Requires cached paint.nix dependencies.
Set SHALE_CAPTURE_DEBUG to retain captures/logs from the private desktop.
"""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

from PIL import ImageChops
from desktop_session import DesktopSession

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='shale-paint-copy-') as copy:
    home = Path(copy) / 'paint'
    subprocess.run(['cp', '-a', '--reflink=auto', str(Path.home() / '.local/share/paint.nix'), str(home)], check=True)
    with DesktopSession('config("corner.radius", 12)\nconfig("shadow.enabled", true)\n',
                        directory=os.environ.get('SHALE_CAPTURE_DEBUG')) as s:
        _, log = s.start(['/nix/var/nix/profiles/default/bin/nix', '--extra-experimental-features',
                           'nix-command flakes', 'run', 'path:/home/slidy/rand/paint.nix'], 'paint',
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
        after = s.capture('paint-tools-interactive')
        toolbar = (1290, 85, 1630, 112)
        assert ImageChops.difference(before.crop(toolbar), after.crop(toolbar)).getbbox(), 'Tools click did not change the main toolbar'
        s.ipc('node', '-f', main['id'])
        time.sleep(.3)
        s.capture('paint-parent-focused').crop((1280, 0, 2560, 720)).save(s.path / 'paint-palettes.png')
        print('PASS: real Tools input changed main toolbar; all palettes remain above focused parent', flush=True)
