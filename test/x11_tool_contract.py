#!/usr/bin/env python3
"""Render and click a Wine-style undecorated palette; test rule precedence."""
import json
import re
import struct
import subprocess
import time
from pathlib import Path
from desktop_session import DesktopSession, wait_until
try:
    import PIL  # noqa: F401 -- DesktopSession.capture needs Pillow
except ImportError:
    print('SKIP: Pillow (python-pillow) is not installed')
    raise SystemExit(77)


def write_cursor_theme(cursors, sizes):
    """An Xcursor theme whose default cursor is a red square of each size, hot spot at 0,0."""
    cursors.mkdir(parents=True)
    toc, chunks = b'', b''
    for size in sizes:
        toc += struct.pack('<3I', 0xfffd0002, size, 16 + 12 * len(sizes) + len(chunks))
        chunks += struct.pack('<9I', 36, 0xfffd0002, size, 1, size, size, 0, 0, 0)
        chunks += struct.pack('<I', 0xffff0000) * size * size
    (cursors/'default').write_bytes(struct.pack('<4s3I', b'Xcur', 16, 0x10000, len(sizes)) + toc + chunks)


# This fixture asks for square content and tests Motif border geometry.
# Rounded styling is independent of Motif and covered by test_tree.
s = DesktopSession(input_first=False, config='config("corner.radius", 0)\nconfig("shadow.enabled", true)\n')
s.env['XCURSOR_PATH'] = str(s.path/'icons')
write_cursor_theme(s.path/'icons/squares/cursors', (24, 48))
with s:
    env = s.env

    def wait(predicate):
        def done():
            assert s.compositor.poll() is None
            return predicate()
        wait_until(done)

    def command(text):
        s.input(text, settle=0)  # each test step waits for its own result

    def green_pixels(label, ok):
        """Capture until ok(green pixel count) holds (a new frame may be pending)."""
        count = []
        def counted():
            image = s.capture(label)
            assert image.size == (3840, 720)
            count[:] = [sum(color == (0, 255, 0) for color in image.getdata())]
            return ok(count[0])
        wait_until(counted, desc=lambda: '%s green pixels, last count %s' % (label, count))

    env['SHALE_KEEP_TOOL'] = '1'
    overlay, overlay_log = s.start([env['X11_CLIENT_BIN']], 'overlay')
    wait(lambda: 'tool-ready' in overlay_log.read_text())
    s.start_input()
    command('move 600 400 3840 720')  # else the cursor covers a part of the palette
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
    # shale-bf9.16: the client sets no cursor, so Xwayland shows the one of the root window.
    green_pixels('pointer', lambda n: 0 < n < 200 * 120)
    def ipc(*args):
        return subprocess.check_output([env['SHALEC_BIN'], *args], env=env, text=True)
    # The root cursor follows the config. Until Xwayland sets it, the compositor shows its own new
    # cursor: enter the window again and wait for the click, which comes after that.
    for clicks, (key, value, size) in enumerate((('theme', 'squares', 24), ('size', '48', 48)), 1):
        ipc('config', 'cursor.' + key, value)
        command('move 600 400 3840 720')
        command('move 120 120 3840 720')
        command('button 1')
        command('button 0')
        wait(lambda: overlay_log.read_text().count('tool-click 40 30') == clicks)
        green_pixels('cursor.' + key, lambda n: n == 200 * 120 - size * size)
    command('move 600 400 3840 720')
    green_pixels('clicked', lambda n: n == 200 * 120)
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
    # json.loads is the independent decoder: a 5035-byte title with control bytes, quotes and a
    # backslash comes back whole over IPC. Above the 4096-byte Wayland message limit, so grim (an
    # ext-foreign-toplevel client) below still connects only if shale cuts the protocol copy.
    title = ''.join(map(chr, range(1, 32))) + '"q\\b' + 'x' * 5000
    subprocess.run(['xdotool', 'set_window', '--name', title, parent_xid], env=env, check=True)
    wait(lambda: probe()['title'] == title)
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
    # A desktop switch rebases pointer focus, so the cursor now shows; keep it off the palette.
    command('move 600 400 3840 720')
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
    command('move 600 400 3840 720')
    # Dynamic explicit rules override Motif and can be removed again.
    ipc('rule', '-a', '*', 'border=on')
    green_pixels('forced-border', lambda n: n > 0)
    assert_client_frame(2)
    ipc('rule', '-r', 'all')
    green_pixels('restored', lambda n: n == 200 * 120)
    assert_client_frame(0)
    def wait_x(x):
        """A click goes to the place where the X server has the window: wait for each move."""
        wait_until(lambda: 'X=%d' % x in xdotool_geometry(tool_xid).split(),
                   desc=lambda: 'X=%d in %s' % (x, xdotool_geometry(tool_xid)))
    # shale-bf9.43: Xwayland's root covers only non-negative layout space, so shale shifts
    # the layout back to 0,0. A palette on a monitor moved left of 0,0 still gets clicks.
    clicks = overlay_log.read_text().count('tool-click 10 10')
    ipc('monitor', 'HEADLESS-3', '--pos', '-1280,0')
    # The window stays put on screen; only its X coordinates take the offset.
    wait_x(1360)
    # Only Xwayland sees the shifted layout; other clients see the real one.
    mons = json.loads(ipc('query', '-M', '--json'))
    assert next(m for m in mons if m['connector'] == 'HEADLESS-3')['rectangle']['x'] == -1280, mons
    ipc('node', tool_window['id'], '-v', '-1280', '0')
    wait_x(80)
    command('move 90 100 3840 720')
    command('button 1')
    command('button 0')
    wait(lambda: overlay_log.read_text().count('tool-click 10 10') > clicks)
    # Back at 0,0 the offset goes away and the palette still gets clicks. The output of the palette
    # has an automatic position: it makes room, and the palette moves with it.
    clicks = overlay_log.read_text().count('tool-click 10 10')
    ipc('node', tool_window['id'], '-v', '1280', '0')
    wait_x(1360)
    ipc('monitor', 'HEADLESS-3', '--pos', '0,0')
    wait_until(lambda: json.loads(ipc('query', '-n', tool_window['id'], '-T'))['root']['rectangle']['x'] == 1360,
               desc='the palette on its moved output')
    ipc('node', tool_window['id'], '-v', '-1280', '0')
    wait_x(80)
    command('move 90 100 3840 720')
    command('button 1')
    command('button 0')
    wait(lambda: overlay_log.read_text().count('tool-click 10 10') > clicks)
    # shale-6hj: the pointer follows the moved palette to the same point in it. Without a new enter
    # wlroots drops the motion, and Xwayland clicks at the old place.
    clicks = overlay_log.read_text().count('tool-click 10 10')
    ipc('node', tool_window['id'], '-v', '1280', '0')
    wait_x(1360)
    command('move 1370 100 3840 720')
    command('button 1')
    command('button 0')
    wait(lambda: overlay_log.read_text().count('tool-click 10 10') > clicks)
    ipc('node', tool_window['id'], '-v', '-1280', '0')
    wait_x(80)
    # The same, but the palette still covers the pointer after the move, so there is no new enter.
    command('move 130 150 3840 720')
    ipc('node', tool_window['id'], '-v', '20', '0')
    wait_x(100)
    # A click must not raise the parent over the palette, not even for a moment: the press would go
    # to the parent.
    raised = overlay_log.read_text().count('parent-raised')
    command('move 150 150 3840 720')
    command('button 1')
    command('button 0')
    wait(lambda: 'tool-click 50 60' in overlay_log.read_text())
    ipc('node', tool_window['id'], '-v', '-20', '0')
    wait_x(80)
    assert overlay_log.read_text().count('parent-raised') == raised, 'the click raised the parent'
    # shale-6lb: the palette moves itself under the still pointer, where no window was.
    command('move 1150 300 3840 720')
    subprocess.run(['xdotool', 'windowmove', tool_xid, '1090', '245'], env=env, check=True)
    wait_x(1090)
    time.sleep(.4)  # the geometry animation (~200 ms) has no observable end
    command('button 1')
    command('button 0')
    wait(lambda: 'tool-click 60 55' in overlay_log.read_text())
    subprocess.run(['xdotool', 'windowmove', tool_xid, '80', '90'], env=env, check=True)
    wait_x(80)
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
    # shale-bf9.16, what a game does: hide the cursor and warp it, which makes Xwayland lock the
    # pointer. The pointer stays hidden and comes back with the menu.
    go = [str(s.path/name) for name in ('go-hide', 'go-show', 'go-end')]
    game, game_log = s.start([env['X11_CLIENT_BIN'], 'override-redirect', 'on', 'move', '1400', '300', 'map',
                              'wait-file', go[0], 'hide-cursor', 'warp', '100', '60',
                              'wait-file', go[1], 'show-cursor', 'wait-file', go[2]], 'game')
    def pointer_shown(label, shown):
        """The game window is one color, so a second color near the pointer is the cursor."""
        wait_until(lambda: (len(s.capture(label).crop((1490, 350, 1530, 390)).getcolors()) > 1) == shown,
                   desc=lambda: '%s: pointer shown=%s' % (label, shown))
    wait(lambda: 'step map' in game_log.read_text())
    command('move 1500 360 3840 720')
    pointer_shown('game-menu', True)
    Path(go[0]).touch()
    wait(lambda: 'step warp' in game_log.read_text())
    pointer_shown('game-play', False)
    command('move 1505 365 3840 720')
    pointer_shown('game-play-motion', False)
    ipc('config', 'cursor.size', '24')
    pointer_shown('game-play-cursor-size', False)
    Path(go[1]).touch()
    pointer_shown('game-menu-again', True)
    Path(go[2]).touch()
    assert game.wait(timeout=5) == 0, game_log.read_text()
    assert overlay.poll() is None
    print('PASS: fixed client hints, partial configure positions, dynamic Motif/frame extents; '
          '24000 unrounded content pixels and exact corner/interior pointer delivery; rule override/removal; '
          'pointer delivery on a monitor left of 0,0; borderless scratchpad fills its box')
