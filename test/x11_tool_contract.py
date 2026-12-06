#!/usr/bin/env python3
"""Render and click a Wine-style undecorated palette; test rule precedence."""
import os
import json
from pathlib import Path
import re
import select
import subprocess
import tempfile
import time
from desktop_session import wait_until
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
        def done():
            assert compositor.poll() is None
            return predicate()
        wait_until(done)

    def driver_line():
        assert select.select([driver.stdout], [], [], 5)[0]
        return driver.stdout.readline().strip()

    def command(text):
        driver.stdin.write(text + '\n')
        driver.stdin.flush()
        assert driver_line() == 'done ' + text

    def green_pixels(label, ok):
        """Capture until ok(green pixel count) holds (a new frame may be pending)."""
        count = []
        def capture():
            path = Path(directory) / (label + '.png')
            subprocess.run(['grim', str(path)], env=env, check=True, capture_output=True)
            with Image.open(path) as image:
                assert image.size == (3840, 720)
                count[:] = [sum(color == (0, 255, 0) for color in image.convert('RGB').getdata())]
            return ok(count[0])
        wait_until(capture, desc=lambda: '%s green pixels, last count %s' % (label, count))

    try:
        Path(directory, 'shale').mkdir()
        # This fixture asks for square content and tests Motif border geometry.
        # Rounded styling is independent of Motif and covered by test_tree.
        Path(directory, 'shale/init.lua').write_text('config("corner.radius", 0)\nconfig("shadow.enabled", true)\n')
        compositor = start([env.get('SHALE_COMPOSITOR_OVERRIDE', env['SHALE_BIN'])], 'compositor')
        log = Path(directory) / 'compositor.log'
        wait(lambda: (Path(directory) / 'shale-socket').exists() and
             re.search(r'xwayland: DISPLAY=(:\d+)', log.read_text()))
        env['DISPLAY'] = re.search(r'xwayland: DISPLAY=(:\d+)', log.read_text())[1]
        env['SHALE_KEEP_TOOL'] = '1'
        overlay = start([env['X11_CLIENT_BIN']], 'overlay')
        overlay_log = Path(directory) / 'overlay.log'
        wait(lambda: 'tool-ready' in overlay_log.read_text())
        driver = start([env['INPUT_DRIVER_BIN']], 'driver', pipe=True)
        assert driver_line() == 'ready'
        green_pixels('before', lambda n: n == 200 * 120)
        # Input at the top-left pixel catches an invisible rounded clip or
        # stale frame/content offset that a rectangle-only assertion misses.
        command('move 80 90 3840 720')
        command('button 1')
        command('button 0')
        wait(lambda: 'tool-click 0 0' in overlay_log.read_text())
        command('move 90 100 3840 720')
        command('button 1')
        command('button 0')
        wait(lambda: 'tool-click 10 10' in overlay_log.read_text())
        green_pixels('clicked', lambda n: n == 200 * 120)
        def ipc(*args):
            return subprocess.check_output([env['SHALEC_BIN'], *args], env=env, text=True)
        def xdotool_geometry(xid):
            return subprocess.check_output(['xdotool', 'getwindowgeometry', '--shell', xid], env=env, text=True)
        def probe():
            return next((w for w in json.loads(ipc('query', '--windows')) if w['app_id'] == 'XProbe'), None)
        # The compositor manages XProbe at its own pace: under load the tool window can come first.
        wait(probe)
        parent = probe()
        ipc('node',parent['id'],'-t','floating')
        parent_xid=subprocess.check_output(['xdotool','search','--class','XProbe'],env=env,text=True).strip().splitlines()[0]
        subprocess.run(['xdotool','windowmove',parent_xid,'0','0','windowsize',parent_xid,'1000','600'],env=env,check=True)
        wait(lambda: 'WIDTH=1000' in xdotool_geometry(parent_xid))
        # The X geometry changes before Xwayland delivers the resized buffer: wait until the
        # compositor has the 1000x600 buffer, so the capture below is not a stale frame.
        wait(lambda: probe()['content_size'] == {'width': 1000, 'height': 600})
        ipc('node','-f',parent['id'])
        green_pixels('parent-focused', lambda n: n == 200 * 120)  # else the parent obscured its tool palette
        tool_xid = re.search(r'tool-ready (\d+)', overlay_log.read_text())[1]
        def assert_client_frame(border):
            state = []
            def frame_is_ready():
                values = dict(line.split('=') for line in xdotool_geometry(tool_xid).splitlines())
                extents = subprocess.check_output(['xprop', '-id', tool_xid, '_NET_FRAME_EXTENTS'],
                                                  env=env, text=True).split('=', 1)[1]
                state[:] = [values, extents]
                return (tuple(int(values[k]) for k in ('X', 'Y', 'WIDTH', 'HEIGHT')) == (80, 90, 200, 120)
                        and [int(v) for v in extents.split(',')] == [border] * 4)
            wait_until(frame_is_ready, desc=lambda: 'client frame %s, last %s' % (border, state))
        assert_client_frame(0)
        tool_window = next(w for w in json.loads(ipc('query', '--windows')) if w['id'] != parent['id'])
        owner = tool_window['monitor']['name'] + '/' + tool_window['desktop']['name']
        ipc('monitor', tool_window['monitor']['name'], '-a', 'background')
        ipc('desktop', '-f', 'background')
        assert ipc('query', '-d', 'focused', '-D').strip() == 'background', ipc('query', '--windows')
        subprocess.run(['xdotool', 'windowactivate', tool_xid], env=env, check=True)
        time.sleep(.15)  # nothing happens: the activation must not steal focus, so there is no state to wait for
        assert ipc('query', '-d', 'focused', '-D').strip() == 'background', ('background X11 activation stole focus', ipc('query', '--windows'))
        assert 'urgent' in json.loads(ipc('query', '-n', tool_window['id'], '-T'))['root']['flags']
        ipc('desktop', '-f', owner)
        green_pixels('workspace-restored', lambda n: n == 200 * 120)
        ipc('node', tool_window['id'], '-g', 'urgent=on')
        command('move 90 100 3840 720')
        command('button 1')
        command('button 0')
        assert 'urgent' not in json.loads(ipc('query', '-n', tool_window['id'], '-T'))['root']['flags'], ipc('query', '--windows')
        subprocess.run(['xdotool', 'windowactivate', tool_xid], env=env, check=True)
        time.sleep(.1)  # nothing happens: activation must not clear urgent, so there is no state to wait for
        assert 'urgent' not in json.loads(ipc('query', '-n', tool_window['id'], '-T'))['root']['flags'], ipc('query', '--windows')
        # Dynamic explicit rules override Motif and can be removed again.
        ipc('rule', '-a', '*', 'border=on')
        green_pixels('forced-border', lambda n: n > 0)
        assert_client_frame(2)
        ipc('rule', '-r', 'all')
        green_pixels('restored', lambda n: n == 200 * 120)
        assert_client_frame(0)
        # shale-bf9.43: Xwayland's root covers only non-negative layout space, so shale shifts
        # the layout back to 0,0. A palette on a monitor moved left of 0,0 still gets clicks.
        clicks = overlay_log.read_text().count('tool-click 10 10')
        ipc('monitor', 'HEADLESS-3', '--pos', '-1280,0')
        # The window stays put on screen; only its X coordinates take the offset.
        wait_until(lambda: 'X=1360' in xdotool_geometry(tool_xid).split(),
                   desc=lambda: 'X=1360 in ' + xdotool_geometry(tool_xid))
        # Only Xwayland sees the shifted layout; other clients see the real one.
        mons = json.loads(ipc('query', '-M', '--json'))
        assert next(m for m in mons if m['connector'] == 'HEADLESS-3')['rectangle']['x'] == -1280, mons
        ipc('node', tool_window['id'], '-v', '-1280', '0')
        command('move 90 100 3840 720')
        command('button 1')
        command('button 0')
        wait(lambda: overlay_log.read_text().count('tool-click 10 10') > clicks)
        # Back at 0,0 the offset goes away and the palette still gets clicks.
        clicks = overlay_log.read_text().count('tool-click 10 10')
        ipc('node', tool_window['id'], '-v', '1280', '0')
        ipc('monitor', 'HEADLESS-3', '--pos', '0,0')
        wait_until(lambda: 'X=80' in xdotool_geometry(tool_xid).split(),
                   desc=lambda: 'X=80 in ' + xdotool_geometry(tool_xid))
        command('move 90 100 3840 720')
        command('button 1')
        command('button 0')
        wait(lambda: overlay_log.read_text().count('tool-click 10 10') > clicks)
        # A scratchpad window keeps its 2 px border inset; with no border it fills the whole box.
        def xgeometry(xid):
            values = dict(line.split('=') for line in xdotool_geometry(xid).splitlines())
            return tuple(int(values[k]) for k in ('X', 'Y', 'WIDTH', 'HEIGHT'))
        ipc('node', '-f', parent['id'])
        ipc('scratchpad', 'move', 'probe')
        wait_until(lambda: xgeometry(parent_xid)[2:] != (1000, 600),
                   desc=lambda: 'scratchpad geometry, last %s' % (xgeometry(parent_xid),))
        x, y, w, h = xgeometry(parent_xid)
        ipc('rule', '-a', 'XProbe', 'border=off')
        ipc('scratchpad', 'hide', 'probe')
        ipc('scratchpad', 'toggle', 'probe')
        wait_until(lambda: xgeometry(parent_xid) == (x - 2, y - 2, w + 4, h + 4),
                   desc=lambda: 'borderless scratchpad %s, bordered was %s' %
                   (xgeometry(parent_xid), (x, y, w, h)))
        ipc('rule', '-r', 'all')
        assert overlay.poll() is None
        print('PASS: fixed client hints, partial configure positions, dynamic Motif/frame extents; '
              '24000 unrounded content pixels and exact corner/interior pointer delivery; rule override/removal; '
              'pointer delivery on a monitor left of 0,0; borderless scratchpad fills its box')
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
