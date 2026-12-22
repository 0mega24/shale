#!/usr/bin/env python3
"""The surface that gets a press keeps the pointer until the last release, also outside its box.

Two headless outputs side by side: A | B tiled on the west one, C alone on the east one. Each
window is 100x100, in the middle of its tile.
"""
import json
import sys
from desktop_session import DesktopSession, wait_until

WIDTH, HEIGHT = 1280, 720
session = DesktopSession('config("border_width", 0)\nconfig("window_gap", 0)\n'
                         'config("focus_follows_pointer", true)\n'
                         'profile("still", {geometry = {duration_ms = 0}, open = {duration_ms = 0}, '
                         'close = {duration_ms = 0}})\nconfig("animation.profile", "still")\n')
session.env.update(WLR_HEADLESS_OUTPUTS='1', SHALE_HEADLESS_EXTRA_OUTPUTS='1')
logs, failures = {}, []


def windows():
    return {w['app_id']: w for w in json.loads(session.ipc('query', '--windows'))}


def focused():
    return next((app for app, w in windows().items() if w['focused']), None)


def mapped(client):
    wait_until(lambda: client.stdout.readline().strip() == 'mapped', 5, 'the client')


def spawn(app, action='log', **extra):
    client, logs[app] = session.start([session.env['HEADLESS_CLIENT_BIN']], app, pipe=True, extra={
        'SHALE_HEADLESS_APP_ID': app, 'SHALE_POINTER_LOG': action, **extra})
    mapped(client)
    session.wait(lambda: focused() == app)
    return client


def origin(app):
    box = windows()[app]['rectangle']
    return box['x'] + (box['width'] - 100) // 2, box['y'] + (box['height'] - 100) // 2


def close(app, client):
    client.kill()
    session.wait(lambda: app not in windows())


def move(point):
    x, y = point
    session.input(f'move {x} {y} {2 * WIDTH} {HEIGHT}')


def last(app, event):
    """Wait until the client logs this event: then a later one belongs to the next step."""
    wait_until(lambda: logs[app].read_text().rstrip().endswith(event), 5, f'{event} in {app}')


def button(state):
    session.input(f'button {state}')


def expect(what, steps, **want):
    """Run the steps; each client named in want gets these events and no others."""
    start = {app: len(logs[app].read_text().splitlines()) for app in want}
    for step in steps:
        step()

    def events():
        return {app: logs[app].read_text().splitlines()[n:] for app, n in start.items()}
    try:
        wait_until(lambda: events() == want, 5)
    except AssertionError:
        failures.append(what)
        print(f'FAIL: {what}:\n  got  {events()}\n  want {want}', file=sys.stderr)


def to(point):
    return lambda: move(point)


def press():
    button(1)


def release():
    button(0)


def expect_focus(app, what):
    if focused() != app:
        failures.append(what)
        print(f'FAIL: {what}: {focused()} has the focus, not {app}', file=sys.stderr)


def inside(app, x=50, y=50):
    """A point of the desktop from a point in the window."""
    left, top = origin(app)
    return left + x, top + y


def seen(app, point):
    """The same point as the window gets it."""
    left, top = origin(app)
    return f'{point[0] - left} {point[1] - top}'


with session:
    west, east = session.ipc('query', '-M').split()
    move((5, 700))
    session.ipc('monitor', '-f', west)
    client_a = spawn('A')
    client_b = spawn('B')
    session.ipc('monitor', '-f', east)
    spawn('C')

    # Over a neighbour and onto the other monitor; the release goes to A, then C gets its enter
    # without a motion. The keyboard focus stays.
    a, b, c = inside('A'), inside('B', 60, 90), inside('C', 90, 80)
    move(a)
    last('A', 'enter 50 50')
    expect('hold on a window', [press, to(b), to(c)],
           A=['button 1', 'motion ' + seen('A', b), 'motion ' + seen('A', c)], B=[], C=[])
    expect_focus('A', 'focus_follows_pointer in a hold')
    expect('release', [release], A=['button 0', 'leave'], B=[], C=['enter 90 80'])
    expect('past the left edge', [press, to(b), release], A=[], B=['enter 60 90'],
           C=['button 1', 'motion ' + seen('C', b), 'button 0', 'leave'])

    # A layer surface and its popup, 32 px high at the top of the west monitor.
    session.ipc('monitor', '-f', west)
    layer, logs['layer'] = session.start(
        [session.env['LAYER_SHELL_CLIENT_BIN']], 'layer', pipe=True,
        extra={'SHALE_POINTER_LOG': 'log', 'SHALE_LAYER_POPUP': '1'})
    mapped(layer)
    session.wait(lambda: windows()['A']['rectangle']['y'] == 32)
    a = inside('A')
    move((100, 10))
    last('layer', 'enter 100 10')
    expect('hold on a layer surface', [press, to(a), to(c), release], A=[], C=['enter 90 80'],
           layer=['button 1', 'motion %d %d' % a, 'motion %d %d' % c, 'button 0', 'leave'])
    move((300, 16))
    last('layer', 'enter 8 8')
    expect('hold on a popup', [press, to(a), release], A=['enter 50 50'],
           layer=['button 1', 'motion %d %d' % (a[0] - 292, a[1] - 8), 'button 0', 'leave'])
    layer.kill()
    session.wait(lambda: windows()['A']['rectangle']['y'] == 0)

    # The pressed surface goes away in the hold: the next motion enters what is there.
    for action in ('unmap', 'log'):
        close('B', client_b)
        client_b = spawn('B', action)
        move(inside('B'))
        press()
        if action == 'unmap':
            session.wait(lambda: 'B' not in windows())
        else:
            close('B', client_b)
        expect('the pressed window is gone, ' + action, [to(c), release], C=['enter 90 80'])
        client_b.kill()
        client_b = spawn('B')

    # A drag leaves the source and enters the windows under it.
    close('B', client_b)
    client_b = spawn('B', 'drag')
    move(inside('B'))
    press()
    last('B', 'leave')
    # The window under the pointer gets its enter with the drop, without a motion.
    expect('drag and drop', [to(c), release], C=['drag-enter 90 80', 'enter 90 80'])

    # A lock takes the pointer from the pressed window; the hold does not come back with the unlock.
    move(inside('A'))
    press()
    lock, _ = session.start([session.env['LOCK_CLIENT_BIN'], '--map'], 'lock', pipe=True)
    wait_until(lambda: lock.stdout.readline().strip() == 'locked', 5, 'the lock')
    last('A', 'leave')
    expect('locked in a hold', [to(inside('A', 60, 60)), release], A=[])
    lock.stdin.write('unlock\n')
    lock.stdin.flush()
    assert lock.wait(timeout=5) == 0
    expect('after the unlock', [to(c)], C=['enter 90 80'])

    # A press opens a menu, 40x40 in the corner of its window. The window fills its tile.
    close('A', client_a)
    session.ipc('monitor', '-f', west)
    menu = spawn('M', SHALE_HEADLESS_POINTER='menu')

    def said(text):
        return lambda: wait_until(lambda: menu.stdout.readline().strip() == text, 5, text)
    box = windows()['M']['rectangle']
    item, body = ((box['x'] + d, box['y'] + d) for d in (20, 60))
    b = inside('B')
    to_b = 'motion %d %d' % (b[0] - box['x'], b[1] - box['y'])
    move(body)
    last('M', 'enter 60 60')
    # The menu gets the pointer and the release, as one that opens on a click does.
    expect('drag into the menu', [press, said('menu'), to(item), to(b), to(item), release], B=[],
           M=['button 1', 'leave', 'enter 20 20', 'leave', 'enter 20 20', 'button 0'])
    expect('hold on the menu', [press, to(body), to(b), release], B=[],
           M=['button 1', 'motion 60 60', to_b, 'button 0', 'leave'])
    # The focus goes to another window and closes the menu: the hold goes on.
    move(body)
    last('M', 'enter 60 60')
    node_b = windows()['B']['id']
    expect('the menu closes in a hold',
           [press, lambda: session.ipc('node', node_b, '-f'), said('menu closed'), to(b), release],
           B=['enter 50 50'], M=['button 1', to_b, 'button 0', 'leave'])
    move(body)
    press()
    said('menu')()
    move(item)
    last('M', 'enter 20 20')
    expect('the menu with the pointer closes in a hold',
           [lambda: session.ipc('node', node_b, '-f'), said('menu closed'), to(b), release],
           B=['enter 50 50'])

    # A press with the modifier on another window closes the menu and moves that window.
    session.ipc('node', node_b, '-t', 'floating')
    box, start = (windows()[app]['rectangle'] for app in 'MB')
    move((box['x'] + 60, box['y'] + 60))
    press()
    said('menu')()
    release()
    grip = inside('B')
    session.input('modifiers 64')
    move(grip)
    press()
    move((grip[0] + 30, grip[1]))
    release()
    session.input('modifiers 0')
    said('menu closed')()
    if windows()['B']['rectangle']['x'] != start['x'] + 30:
        failures.append('move')
        print(f"FAIL: move with a menu open: {start} {windows()['B']['rectangle']}", file=sys.stderr)
    session.ipc('node', node_b, '-t', 'tiled')

    # A press gives the focus first: a middle click pastes the selection, which comes with the focus.
    session.ipc('config', 'focus_follows_pointer', 'false')
    spawn('S', 'selection')
    session.ipc('node', node_b, '-f')
    move(inside('S'))
    last('S', 'enter 50 50')
    expect('press on a window without the focus', [press, release],
           S=['selection', 'button 1', 'button 0'])

    # A menu in a drag takes the release from it: the drag ends, and the next click gives the focus.
    spawn('D', 'drag', SHALE_HEADLESS_POINTER='menu')
    move(inside('D'))
    press()
    wait_until(lambda: 'button 1\nleave' in logs['D'].read_text(), 5, 'the drag')
    release()
    move(inside('B'))
    press()
    release()
    expect_focus('B', 'click after a menu in a drag')

if failures:
    sys.exit(1)
print('pointer_hold_contract: all checks passed')
