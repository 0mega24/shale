#!/usr/bin/env python3
"""focus_follows_pointer, pointer_follows_focus and pointer_follows_monitor (shale-fve.7), and the
monitor of a new window and of a layer surface without an output (shale-fve.5).

Two headless outputs side by side: A | B tiled on the west one, C alone on the east one. The
pointer position is read from a capture: only the cursor image has white pixels.
"""
import json
import os
import re
import signal
import sys
import time
from desktop_session import DesktopSession, wait_until
try:
    import PIL  # noqa: F401 -- DesktopSession.capture needs Pillow
except ImportError:
    print('SKIP: Pillow (python-pillow) is not installed')
    raise SystemExit(77)

WIDTH, HEIGHT = 1280, 720
KEYS = ('focus_follows_pointer', 'pointer_follows_focus', 'pointer_follows_monitor')

session = DesktopSession('config("border_width", 0)\n'
                         'profile("stands", {hide = {duration_ms = 600000}, show = {duration_ms = 0}, '
                         'open = {duration_ms = 0}, geometry = {duration_ms = 0}, close = {duration_ms = 600000}})\n')
session.env.update(WLR_HEADLESS_OUTPUTS='1', SHALE_HEADLESS_EXTRA_OUTPUTS='1')
failures = []


def check(cond, message):
    if not cond:
        failures.append(message)
        print('FAIL:', message, file=sys.stderr)


def windows():
    return {w['app_id']: w for w in json.loads(session.ipc('query', '--windows'))}


def focused():
    return next((app for app, w in windows().items() if w['focused']), None)


def focused_monitor():
    return session.ipc('query', '-M', '-m', 'focused').strip()


def spawn(app, **extra):
    # The benchmark buffer fills the tile; the client waits on its stdin.
    client, _ = session.start([session.env['HEADLESS_CLIENT_BIN']], app, pipe=True,
                  extra={'SHALE_HEADLESS_APP_ID': app} | (extra or {'SHALE_HEADLESS_BENCHMARK': '1'}))
    session.wait(lambda: focused() == app)
    return client


def close(app, client):
    client.terminate()
    session.wait(lambda: app not in windows())


def expect_pointer(x, y, what):
    """The cursor image starts within a few pixels of its hotspot."""
    seen = []

    def there():
        red = session.capture('pointer').getchannel('R')
        seen[:] = [red.point(lambda v: 255 * (v == 255)).getbbox()]
        return seen[0] and abs(seen[0][0] - x) <= 12 and abs(seen[0][1] - y) <= 12
    try:
        wait_until(there, 2)
    except AssertionError:
        check(False, f'{what}: pointer not at {x},{y}, cursor box {seen}')


def expect_focus(app, what):
    check(focused() == app, f'{what}: {focused()} has the focus, not {app}')


def move(x, y):
    session.input(f'move {x} {y} {2 * WIDTH} {HEIGHT}')


def keys(*on):
    for key in KEYS:
        session.ipc('config', key, 'true' if key in on else 'false')


def focus(app):
    session.ipc('node', windows()[app]['id'], '-f')
    expect_focus(app, 'node -f')


def nudge(x, y, what):
    """A small motion inside one window gives no focus, whatever happened to the scene before."""
    focus('C')
    move(x + 4, y)
    expect_focus('C', 'nudge after ' + what)


def overview(*args):
    session.ipc('overview', *args)
    time.sleep(.4)  # the open and close animation (~200 ms) has no observable state


def lock_session():
    lock, _ = session.start([session.env['LOCK_CLIENT_BIN'], '--map'], 'lock', pipe=True)
    wait_until(lambda: lock.stdout.readline().strip() == 'locked', 5, 'the lock')
    return lock


def unlock(lock):
    lock.stdin.write('unlock\n')
    lock.stdin.flush()
    assert lock.wait(timeout=5) == 0


with session:
    west, east = session.ipc('query', '-M').split()
    move(100, 100)  # over the empty desktop: shale draws its cursor, and the clients keep it
    session.ipc('monitor', '-f', west)
    spawn('A')
    client_b = spawn('B')
    session.ipc('monitor', '-f', east)
    spawn('C')
    # A window takes the pointer once its frame is drawn.
    session.wait(lambda: all(session.capture('drawn').getpixel((x, 200)) != (0, 0, 0)
                             for x in (200, 840, 1480)))

    # The pointer is still on the west monitor: the focused monitor gets what names no output.
    assert windows()['C']['monitor']['name'] == east, windows()['C']
    layer, _ = session.start([session.env['LAYER_SHELL_CLIENT_BIN']], 'layer')
    session.wait(lambda: windows()['C']['rectangle']['y'] == 32)
    assert windows()['A']['rectangle']['y'] == 0, windows()['A']
    layer.terminate()
    session.wait(lambda: windows()['C']['rectangle']['y'] == 0)

    center = {'A': (WIDTH // 4, HEIGHT // 2), 'B': (WIDTH * 3 // 4, HEIGHT // 2),
              'C': (WIDTH * 3 // 2, HEIGHT // 2)}

    # Default: the pointer and the focus do not move each other.
    for key in KEYS:
        assert session.ipc('config', key).strip() == 'false', key
    move(100, 100)
    expect_focus('C', 'default: motion into A')
    focus('B')
    session.ipc('monitor', '-f', east)
    expect_pointer(100, 100, 'default')

    keys('focus_follows_pointer')
    move(110, 110)
    expect_focus('C', 'motion inside a window it was already in')
    move(700, 100)
    expect_focus('B', 'motion into B')
    move(WIDTH + 100, 100)
    expect_focus('C', 'motion into C')
    assert focused_monitor() == east, 'focus by pointer takes the monitor along'
    session.input('button 1')
    move(700, 100)
    session.input('button 0')
    expect_focus('C', 'motion with a button held')
    overview('open')
    move(100, 100)
    expect_focus('C', 'motion in the Overview')
    overview('close')
    nudge(100, 100, 'the Overview')
    unlock(lock_session())
    nudge(104, 100, 'a lock')
    session.ipc('node', windows()['A']['id'], '-s', windows()['B']['id'])
    nudge(108, 100, 'a swap')
    session.ipc('node', windows()['A']['id'], '-s', windows()['B']['id'])
    session.ipc('monitor', '-f', west)
    layer, _ = session.start([session.env['LAYER_SHELL_CLIENT_BIN']], 'layer-west')
    session.wait(lambda: windows()['A']['rectangle']['y'] == 32)
    move(100, 10)
    layer.terminate()
    session.wait(lambda: windows()['A']['rectangle']['y'] == 0)
    nudge(100, 10, 'a layer surface closed')
    move(1000, 100)
    close('B', client_b)
    nudge(1000, 100, 'a window closed')
    session.ipc('monitor', '-f', west)
    spawn('B')

    # T closes, and S gets its space but has not drawn there yet (shale-e4cf): a motion into that space
    # focuses S, a motion inside it does not. S gets the keyboard, not the wallpaper that shows there.
    session.ipc('monitor', '-f', east)
    wallpaper, _ = session.start([session.env['LAYER_SHELL_CLIENT_BIN']], 'wallpaper', pipe=True,
                                 extra={'SHALE_LAYER_LAYER': 'background', 'SHALE_LAYER_FRAMES': '1'})
    slow = spawn('S', SHALE_HEADLESS_POINTER='click', WAYLAND_DEBUG='client')
    client_t = spawn('T')
    place = windows()['T']['rectangle']
    x, y = place['x'] + place['width'] // 2, place['y'] + place['height'] // 2
    move(x, y)
    os.kill(slow.pid, signal.SIGSTOP)
    close('T', client_t)
    nudge(x, y, 'a window closed and the next one has not drawn')
    move(100, 100)
    move(x, y)
    expect_focus('S', 'motion into a window that has not drawn its new size')
    os.kill(slow.pid, signal.SIGCONT)
    # S opened, T closed, and the motion.
    session.wait(lambda: len(re.findall(r'wl_keyboard#\d+\.enter', (session.path/'S.log').read_text())) == 3)
    nudge(x, y, 'the window drew its new size')
    # S gets no part of a bound key, also when the binding gives it the focus (shale-bfq7).
    debug, node = session.path/'S.log', windows()['S']['id']
    session.ipc('wm', '--bind', 'F9', '--', session.env['SHALEC_BIN'], 'node', node, '-f')

    def keys_after(start):
        return re.findall(r'wl_keyboard#\d+\.(?:enter|key)\(.*?(\d+, \d|array\[\d+\])\)', debug.read_text()[start:])
    for before, want in (('S', []), ('A', ['array[0]'])):
        focus(before)
        last = 'enter' if before == 'S' else 'leave'  # S can write it late
        session.wait(lambda: re.findall(r'wl_keyboard#\d+\.(enter|leave)', debug.read_text())[-1:] == [last])
        start = len(debug.read_text())
        session.input('key 67 1')  # F9
        session.wait(lambda: focused() == 'S')
        for key in ('key 67 0', 'key 65 1', 'key 65 0'):  # F7 is free
            session.input(key)
        want = want + ['65, 1', '65, 0']

        session.wait(lambda: keys_after(start)[-1:] == want[-1:])
        check(keys_after(start) == want, f'a binding with the focus on {before}: S got {keys_after(start)}, not {want}')
    session.ipc('wm', '--unbind', 'F9')
    # S had the focus last on its screen. When C there gets it from the other screen, S gets no keyboard
    # in between (shale-abk6.19).
    keys()
    box, home = windows()['C']['rectangle'], windows()['C']['desktop']['name']
    session.ipc('monitor', east, '-a', 'void', 'other', 'menu')

    def click_on_c():
        move(box['x'] + box['width'] // 2, box['y'] + box['height'] // 2)
        session.input('button 1')
        session.input('button 0')
    for what, shown, act in (('a click', home, click_on_c), ('node -f', home, lambda: focus('C')),
                             ('node -f to a hidden desktop', 'void', lambda: focus('C'))):
        focus('S')
        session.ipc('desktop', '-f', f'{east}/{shown}')
        focus('A')
        session.wait(lambda: re.findall(r'wl_keyboard#\d+\.(enter|leave)', debug.read_text())[-1:] == ['leave'])
        start = len(debug.read_text())
        act()
        focus('S')
        for key in ('key 65 1', 'key 65 0'):  # F7: S has heard all when it comes
            session.input(key)
        session.wait(lambda: keys_after(start)[-1:] == ['65, 0'])
        got = re.findall(r'wl_keyboard#\d+\.enter', debug.read_text()[start:])
        check(len(got) == 1, f'{what} on the other screen: S got the keyboard {len(got) - 1} times in between')
    keys('focus_follows_pointer')
    # The same for a binding on the release: its press goes to no window, with ~ both go to it. S has the focus.
    prefix = ['modifiers 64', 'key 17 1', 'key 17 0', 'modifiers 0']  # super+w
    down, up, both = 'key 18 1', 'key 18 0', ['18, 1', '18, 0']  # e
    rows = (('@super+e', ['modifiers 64', down, up, 'modifiers 0'], [], True),
            ('@super+e', ['modifiers 64', down, 'modifiers 0', up], [], False),  # super goes up first
            ('~@super+e', ['modifiers 64', down, up, 'modifiers 0'], both, True),
            ('super+w;@e', [*prefix, down, up], [], True),
            ('super+w;~@e', [*prefix, down, up], both, True),
            ('super+w:@e', [*prefix, down, up, down, up, 'key 1 1', 'key 1 0'], [], True),  # Escape ends the table
            ('@e', [down, 'focus', up], ['array[0]'], True))
    for number, (combo, events, want, fires) in enumerate(rows):
        session.ipc('wm', '--bind', combo, '--', 'touch', session.path/f'fired-{number}')
        focus('A' if 'focus' in events else 'S')
        last = 'leave' if 'focus' in events else 'enter'
        session.wait(lambda: re.findall(r'wl_keyboard#\d+\.(enter|leave)', debug.read_text())[-1:] == [last])
        start = len(debug.read_text())
        for event in (*events, 'key 65 1', 'key 65 0'):
            focus('S') if event == 'focus' else session.input(event)
        want = [*want, '65, 1', '65, 0']
        session.wait(lambda: keys_after(start)[-1:] == want[-1:])
        check(keys_after(start) == want, f'{combo} with {events}: S got {keys_after(start)}, not {want}')
        if fires:
            session.wait((session.path/f'fired-{number}').exists)
        session.ipc('wm', '--unbind', combo)
    check(not (session.path/'fired-1').exists(), '@super+e fired without super')
    close('S', slow)
    wallpaper.terminate()

    # A desktop with nothing or with D comes on screen while the last one, with C or with a window
    # that has a popup, still fades out: the fading windows take no input (shale-1p4).
    home, profile = windows()['C']['desktop']['name'], session.ipc('config', 'animation.profile').strip()
    session.ipc('desktop', '-f', 'other')
    client_d = spawn('D')
    session.ipc('desktop', '-f', 'menu')
    menu, _ = session.start([session.env['DESKTOP_PROTOCOL_CLIENT_BIN']], 'menu', pipe=True)
    session.wait(lambda: focused() == 'desktop-protocol-test')
    menu.stdin.write('geometry-popup\n')
    menu.stdin.flush()
    # The content is 100x100 in the center of the window, the popup is at its corner.
    popup = center['C'][0] - 40, center['C'][1] - 40
    session.wait(lambda: session.capture('menu').getpixel(popup) == (192, 192, 192))
    session.ipc('config', 'animation.profile', 'stands')
    for old, new, want, (x, y) in ((home, 'void', None, center['C']), (home, 'other', 'D', center['C']),
                                   ('menu', 'void', None, popup)):
        for act in ('motion', 'click'):
            keys()
            session.ipc('desktop', '-f', f'{east}/{old}')
            # The motion enters the window, the click has the pointer in it already.
            move(100 if act == 'motion' else x, y)
            keys('focus_follows_pointer')
            session.ipc('desktop', '-f', f'{east}/{new}')
            if act == 'motion':
                move(x, y)
            else:
                session.input('button 1')
                session.input('button 0')
            shown = session.ipc('query', '-D', '-d', 'focused').strip()
            check(focused() == want and shown == new,
                  f'{act} over {old} that fades out to {new}: the focus is {focused()} on {shown}')
    session.ipc('config', 'animation.profile', profile)
    close('D', client_d)
    menu.kill()
    session.ipc('desktop', '-f', f'{east}/{home}')

    keys('focus_follows_pointer', 'pointer_follows_focus')
    focus('C')
    move(100, 100)
    expect_focus('A', 'motion into A, two keys')
    expect_pointer(100, 100, 'focus by pointer does not move the pointer')

    keys('pointer_follows_focus')
    focus('C')
    move(100, 100)
    for app in ('A', 'B', 'C'):
        focus(app)
        expect_pointer(*center[app], f'pointer_follows_focus: {app}')
    move(700, 100)
    session.input('button 1')
    session.input('button 0')
    expect_focus('B', 'click')
    expect_pointer(700, 100, 'a click does not move the pointer')
    session.input('button 1')
    focus('C')
    session.input('button 0')
    expect_pointer(700, 100, 'focus change with a button held')
    overview('open')
    focus('A')
    overview('close')
    expect_pointer(700, 100, 'focus change in the Overview')
    # With current-desktop, C is the only card on the east monitor, centred there.
    overview('open', '--mode', 'expose', '--filter', 'current-desktop')
    x, y = center['C'][0] + 80, center['C'][1] + 60
    move(x, y)
    session.input('button 1')
    session.input('button 0', settle=.4)
    expect_focus('C', 'Overview click')
    expect_pointer(x, y, 'an Overview click does not move the pointer')
    overview('open', '--mode', 'expose')
    for key in ('key 15 1', 'key 15 0', 'key 28 1', 'key 28 0'):  # Tab, Return
        session.input(key)
    time.sleep(.4)
    check(focused() in ('A', 'B'), f'Overview Tab+Return: {focused()} has the focus')
    expect_pointer(*center[focused()], 'an Overview key moves the pointer')
    # Alone on a desktop, a new window can get the memory of the one that closed.
    session.ipc('monitor', east, '-a', 'reuse')
    session.ipc('desktop', '-f', 'reuse')
    for i in range(4):
        move(100, 100)
        client = spawn('D')
        expect_pointer(*center['C'], f'new window {i} in place of a closed one')
        close('D', client)
    session.ipc('desktop', '-f', east + '/' + windows()['C']['desktop']['name'])

    keys('pointer_follows_monitor')
    session.ipc('monitor', '-f', east)
    expect_pointer(WIDTH * 3 // 2, HEIGHT // 2, 'pointer_follows_monitor: east')
    session.ipc('monitor', '-f', west)
    expect_pointer(WIDTH // 2, HEIGHT // 2, 'pointer_follows_monitor: west')
    session.ipc('monitor', east, '-a', 'empty')
    session.ipc('desktop', '-f', 'empty')
    expect_pointer(WIDTH * 3 // 2, HEIGHT // 2, 'pointer_follows_monitor: empty east desktop')
    session.ipc('desktop', '-f', east + '/' + windows()['C']['desktop']['name'])
    move(100, 100)
    focus('C')
    expect_pointer(100, 100, 'same monitor')

    # A launcher holds the keyboard. When it closes, the last request before that counts.
    keys()
    home = windows()['A']['desktop']['name']
    session.ipc('desktop', '-f', west + '/' + home)
    session.ipc('monitor', west, '-a', 'away')
    clients = [spawn('H'), spawn('S')]
    ask_hidden = ('node', '-f', windows()['H']['id'])
    session.ipc('node', windows()['H']['id'], '-d', west + '/away')
    session.ipc('scratchpad', 'move', 'pad')
    toggle = ('scratchpad', 'toggle', 'pad')
    for requests, want in (([], 'B'), ([ask_hidden], 'H'), ([ask_hidden, ('desktop', '-f', west + '/' + home)], 'B'),
                           ([('desktop', '-f', west + '/away')], 'H'), ([('monitor', '-f', east)], 'C'),
                           ([ask_hidden, ('monitor', '-f', east)], 'C'), ([toggle], None),
                           ([toggle, ask_hidden], 'H'), ([toggle, ('scratchpad', 'hide', 'pad')], 'B')):
        focus('B')
        launcher, log = session.start([session.env['LAYER_SHELL_CLIENT_BIN']], 'launcher', extra={'SHALE_LAYER_KEYBOARD': '1'})
        session.wait(lambda: 'mapped' in log.read_text() and focused() is None)
        for request in requests:
            session.ipc(*request)
        check(focused() is None, f'{requests}: the launcher lost the keyboard')
        launcher.kill()
        launcher.wait()
        expect_focus(want, f'{requests} behind a launcher')
        if want is None:  # no query names a scratchpad window; a toggle hides it when it has the focus
            session.ipc(*toggle)
            expect_focus('B', 'the scratchpad window had no focus')
    for app, client in zip('HS', clients):
        close(app, client)
    session.ipc('desktop', '-f', west + '/' + home)

    # No loop: the moved pointer gives no focus, also not on the next small motion.
    keys(*KEYS)
    focus('A')
    expect_pointer(*center['A'], 'all keys: A')
    keys('focus_follows_pointer', 'pointer_follows_monitor')
    focus('C')
    session.ipc('node', windows()['A']['id'], '-f')
    expect_pointer(WIDTH // 2, HEIGHT // 2, 'all but pointer_follows_focus: west')
    move(WIDTH // 2 + 4, HEIGHT // 2)
    expect_focus('A', 'motion after the monitor moved the pointer onto B')

    # A lock ignores the keys, and the unlock does not catch up.
    keys('pointer_follows_monitor')
    move(100, 100)
    lock = lock_session()
    session.ipc('monitor', '-f', east)
    unlock(lock)
    expect_pointer(100, 100, 'monitor focus while locked')

    keys('pointer_follows_focus')
    # A press that the pointer device sent twice ends with one release.
    for button in ('button 1', 'button 1', 'button 0'):
        session.input(button)
    focus('C')
    expect_pointer(*center['C'], 'focus change after a repeated press')

    # Last, because its picture stands: a closed window that fades out over G takes no input.
    # G draws at its size, so only the lookup below E finds it, and it keeps its size when E closes.
    session.ipc('config', 'animation.profile', 'stands')
    session.ipc('desktop', '-f', f'{east}/void')
    keys('focus_follows_pointer')
    spawn('G', SHALE_HEADLESS_POINTER='log')
    client_e = spawn('E')
    session.ipc('node', windows()['E']['id'], '-t', 'floating')
    session.wait(lambda: windows()['G']['content_size'] == {'width': WIDTH, 'height': HEIGHT})
    focus('A')
    move(100, 100)
    close('E', client_e)
    focus('A')
    move(*center['C'])
    expect_focus('G', 'motion over a closed window that fades out')

if failures:
    sys.exit(1)
print('pointer_focus_contract: all checks passed')
