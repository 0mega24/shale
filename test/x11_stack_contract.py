#!/usr/bin/env python3
"""The X server has the windows in the order that the screen shows, so a click goes to the window that
is seen (shale-19l, shale-fzi, shale-6lb, shale-1p4).

Each X11 window has its own colour. After each change the colours of a capture are compared with the
top X window at the same points: first the reviewed cases with a real click, then a random walk.

To count clicks that go to the wrong window, before and after a change: the part swaps with SHALE_STACK_SWAPS=900
runs so many, SHALE_STACK_STOP=0.03 stops X in each of them until just after the click (22 ms and up to 0.03 s more).
"""
import contextlib
import json
import os
import random
import signal
import subprocess
import sys
import threading
import time
from pathlib import Path
from desktop_session import DesktopSession, wait_until
try:
    import PIL  # noqa: F401 -- DesktopSession.capture needs Pillow
except ImportError:
    print('SKIP: Pillow (python-pillow) is not installed')
    raise SystemExit(77)

SEED, STEPS = int(os.environ.get('SHALE_STACK_SEED', '19')), int(os.environ.get('SHALE_STACK_STEPS', '80'))
SWAPS, STOP = int(os.environ.get('SHALE_STACK_SWAPS', '0')), float(os.environ.get('SHALE_STACK_STOP', '0'))
WIDTH, HEIGHT, BORDER = 1280, 720, 2
STILL = 'profile("still", {' + ', '.join(
    '%s = {duration_ms = 0}' % kind for kind in ('open', 'show', 'hide', 'close', 'geometry')) + '})\n'
session = DesktopSession(STILL + 'profile("stands", {hide = {duration_ms = 600000}, show = {duration_ms = 0},'
                         ' geometry = {duration_ms = 600000, curve = "linear"}})\n'
                         'config("animation.profile", "still")\nconfig("border_width", %d)\n'
                         'config("window_gap", 0)\nconfig("corner.radius", 0)\n' % BORDER)
session.env['WLR_HEADLESS_OUTPUTS'] = '1'
logs, xids, nodes, colors = {}, {}, {}, {}


def ipc(*args):
    """Runs a command; the walk also tries some that the state does not allow."""
    subprocess.run([session.env['SHALEC_BIN'], *map(str, args)], env=session.env, capture_output=True)


def read(path):
    try:
        return path.read_text()
    except OSError:  # the process is gone
        return ''


def windows():
    return {'W' if w['app_id'] == 'W' else w['title']: w for w in json.loads(session.ipc('query', '--windows'))}


def spawn(name, presses=9, steps=(), late=False):
    """late: shale sees nothing of the window before its map request is there too."""
    colors[name] = (40 * len(colors) + 40, 200, 90)
    red, green, blue = colors[name]
    if late:
        os.kill(session.compositor.pid, signal.SIGSTOP)
    client, logs[name] = session.start([session.env['X11_CLIENT_BIN'], 'name', name, 'color',
                                   str(red << 16 | green << 8 | blue), *steps, 'map', *['press'] * presses], name)
    if late:
        wait_until(lambda: 'step map' in logs[name].read_text(), 5, name)
        os.kill(session.compositor.pid, signal.SIGCONT)
    session.wait(lambda: name in windows())
    nodes[name] = windows()[name]['id']
    xids[logs[name].read_text().split()[1]] = name
    return client


def still_click(names):
    """The windows that get a click at the pointer, where it is."""
    before = {n: logs[n].read_text().count('press ') for n in names}
    session.input('button 1', settle=0)
    session.input('button 0', settle=0)

    def got():
        return [n for n in names if logs[n].read_text().count('press ') > before[n]]
    wait_until(got, 5, 'a click')
    return got()


def close(clients):
    for name, client in clients.items():
        client.kill()
        session.wait(lambda: name not in windows())
        del nodes[name], logs[name], colors[name]


def x_server():
    # It has the session id of the compositor, and is no child of it.
    return next(int(stat.parent.name) for stat in Path('/proc').glob('[0-9]*/stat')
                if '(Xwayland)' in (text := read(stat)) and int(text.rsplit(')')[1].split()[3]) == session.compositor.pid)


def stop_x(seconds, server=None):
    """X does nothing for this time. The timer ends it, also when shale waits for X and does not answer here."""
    server = server or x_server()
    os.kill(server, signal.SIGSTOP)

    def go_on():
        with contextlib.suppress(ProcessLookupError):
            os.kill(server, signal.SIGCONT)
    threading.Timer(seconds, go_on).start()
    return server


def swaps(rounds):
    """Two tiles of one size change places under a still pointer: each click goes to the one that is there,
    in the last rounds before the X server has moved them."""
    clients = {name: spawn(name, rounds) for name in 'PQ'}
    server = x_server()  # once: a stop right after a click can find X between two moves
    session.input(f'move 300 300 {WIDTH} {HEIGHT}')
    wrong = 0
    for i in range(rounds):
        if i >= rounds - 5:
            stop_x(.3, server)
        elif STOP:
            stop_x(.022 + random.random() * STOP, server)
        ipc('node', nodes['P'], '-s', nodes['Q'])
        time.sleep(.02)
        name = next(n for n, w in windows().items() if w['rectangle']['x'] == 0)
        got = still_click(clients)
        if got != [name]:
            wrong += 1
            stack = subprocess.check_output([session.env['X11_CLIENT_BIN'], 'stack'], env=session.env, text=True)
            print(f'FAIL: swap {i} of {rounds} (X stopped: {i >= rounds - 5}): the click at 300,300 went to {got}, not to {name}.',
                  *(f'{n}: shale {windows()[n]["rectangle"]}, log {logs[n].read_text().splitlines()[-3:]}.' for n in clients),
                  f'X ids {xids}, X order and boxes {stack.splitlines()}', file=sys.stderr)
    close(clients)
    print(f'swaps: {wrong} of {rounds} clicks went to the wrong window', file=sys.stderr)
    return not wrong


def fades():
    """A click while the last desktop fades out goes to the window of the new one (shale-1p4), also when X still
    has the old order (shale-8l6a)."""
    clients, good = {}, True
    for name, desktop in (('P', 'one'), ('Q', 'two')):
        ipc('desktop', '-f', desktop)
        clients[name] = spawn(name)
    place('Q', 200, 200, 300, 200)  # over P, also while it fades
    session.input(f'move 300 300 {WIDTH} {HEIGHT}')
    ipc('config', 'animation.profile', 'stands')
    for name, desktop, stopped in (('P', 'one', 0), ('Q', 'two', 0), ('P', 'one', .3), ('Q', 'two', .3)):
        if stopped:
            stop_x(stopped)
        ipc('desktop', '-f', desktop)
        time.sleep(.1)  # X gets the new order
        got = still_click(clients)
        if got != [name]:
            print(f'FAIL: fade to desktop {desktop}, X stopped for {stopped} s: the click went to {got}, not to {name}', file=sys.stderr)
            good = False
    # X answers too late: after 2 s the click goes out all the same, to the window that is on top in X.
    stop_x(2.6)
    ipc('desktop', '-f', 'one')
    time.sleep(.1)
    if (got := still_click(clients)) != ['Q']:
        print(f'FAIL: X stopped for 2.6 s: the click waited for X and went to {got}', file=sys.stderr)
        good = False
    ipc('config', 'animation.profile', 'still')
    close(clients)
    ipc('desktop', '-f', 'one')
    return good


def slides():
    """A float slides under a still pointer and the one that was there goes, while X is behind. A later click is at
    the point on the screen."""
    clients = {name: spawn(name) for name in 'PQ'}
    place('P', 200, 200, 300, 200)
    place('Q', 800, 200, 300, 200)
    session.input(f'move 300 300 {WIDTH} {HEIGHT}', settle=.3)
    stop_x(.3)
    ipc('node', nodes['Q'], '-v', -600, 0)
    ipc('node', nodes['P'], '-d', 'two')
    time.sleep(.6)
    try:
        good = still_click(clients) == ['Q'] and 'press 98 98 0' in logs['Q'].read_text()
    except AssertionError:
        good = False
    if not good:
        print(f'FAIL: a float slid under the pointer, the click at 98,98: {[logs[n].read_text().splitlines()[-2:] for n in clients]}',
              file=sys.stderr)
    close(clients)
    return good


def animated():
    """While a tile becomes a float, X has it at its new place already. Hover, click and the place in the window
    follow that place, not the picture on its way there, for X11 and for Wayland windows."""
    good = True
    for name in 'QW':
        clients = {'P': spawn('P')}  # the tile behind the float
        if name == 'Q':
            clients['Q'] = spawn('Q')
        else:
            clients['W'], logs['W'] = session.start([session.env['HEADLESS_CLIENT_BIN']], 'W', extra={
                'SHALE_HEADLESS_POINTER': 'log', 'SHALE_HEADLESS_APP_ID': 'W'})
            session.wait(lambda: 'W' in windows())
            nodes['W'], colors['W'] = windows()['W']['id'], None
        ipc('config', 'focus_follows_pointer', 'true')
        # The tile is at 640,0 640x720, the float at 320,144 640x432: only the float, both, only the tile.
        for x, y, want in ((500, 360, name), (800, 360, name), (1100, 60, 'P')):
            session.input(f'move 100 60 {WIDTH} {HEIGHT}', settle=.3)
            ipc('config', 'animation.profile', 'stands')
            stop_x(.1)  # the pointer gets there before X has moved the window
            ipc('node', nodes[name], '-t', 'floating')
            session.input(f'move {x} {y} {WIDTH} {HEIGHT}', settle=.3)
            hover = next((n for n, w in windows().items() if w['focused']), None)
            clicked = still_click(clients)
            focus = next((n for n, w in windows().items() if w['focused']), None)
            at = [line.split()[1:3] for line in logs[clicked[0]].read_text().splitlines() if line.startswith('press ')][-1]
            box = windows()[want]['rectangle']
            place_in = [str(x - box['x'] - BORDER), str(y - box['y'] - BORDER)]
            if (hover, clicked, focus, at) != (want, [want], want, place_in):
                print(f'FAIL: {name} becomes a float, the pointer is at {x},{y}: hover on {hover}, focus on {focus}, '
                      f'click to {clicked} at {at}; want {want} at {place_in}', file=sys.stderr)
                good = False
            ipc('config', 'animation.profile', 'still')
            ipc('node', nodes[name], '-t', 'tiled')
        ipc('config', 'focus_follows_pointer', 'false')
        # The menu of a panel at 300,16 stays above a window that becomes fullscreen.
        panel, log = session.start([session.env['LAYER_SHELL_CLIENT_BIN']], 'panel', extra={
            'SHALE_POINTER_LOG': 'log', 'SHALE_LAYER_LAYER': 'overlay', 'SHALE_LAYER_POPUP': '1'})
        session.wait(lambda: 'mapped' in log.read_text())
        ipc('config', 'animation.profile', 'stands')
        ipc('node', nodes[name], '-t', 'fullscreen')
        session.input(f'move 300 16 {WIDTH} {HEIGHT}')
        session.input('button 1', settle=0)
        session.input('button 0')
        try:
            wait_until(lambda: log.read_text().splitlines()[-3:] == ['enter 8 8', 'button 1', 'button 0'], 5)
        except AssertionError:
            print(f'FAIL: {name} becomes fullscreen below the menu of a panel, the menu got '
                  f'{log.read_text().splitlines()}', file=sys.stderr)
            good = False
        ipc('config', 'animation.profile', 'still')
        panel.kill()
        panel.wait()
        close(clients)
    return good


def undrawn():
    """A window that opened on a hidden desktop has not drawn its tile yet when it is shown. It gets a click there
    all the same (shale-89ym)."""
    ipc('rule', '-a', 'XStep', 'desktop=two')
    clients = {'P': spawn('P')}
    ipc('rule', '-r', 'all')
    stop_x(.3)
    ipc('desktop', '-f', 'two')
    try:
        good = click('a window that has not drawn', 'P', 900, 300)
    except AssertionError:
        print('FAIL: a click in a window that has not drawn there yet goes to no window', file=sys.stderr)
        good = False
    close(clients)
    ipc('desktop', '-f', 'one')
    return good


def behind(dies=False):
    """X hangs after a swap of two tiles (shale-89ym). A ctrl-click waits for X with its keys, in their order. The
    pointer waits for nobody: a Wayland window gets its click, also when X dies with a click that waits."""
    wayland, logs['W'] = session.start([session.env['HEADLESS_CLIENT_BIN']], 'W', extra={'SHALE_HEADLESS_POINTER': 'click'})
    session.wait(lambda: 'shale-contract-test' in windows())
    clients, good = {name: spawn(name) for name in 'PQ'}, True

    def click_at(name):
        box = windows()[name]['rectangle']
        session.input(f"move {box['x'] + 50} {box['y'] + 50} {WIDTH} {HEIGHT}", settle=0)
        session.input('button 1', settle=0)
        session.input('button 0', settle=0)

    if not dies:
        stop_x(.3)
        ipc('node', nodes['P'], '-s', nodes['Q'])
        for command in ('key 29 1', 'modifiers 4'):
            session.input(command, settle=0)
        click_at('P')
        for command in ('key 29 0', 'modifiers 0'):
            session.input(command, settle=0)
        try:
            wait_until(lambda: 'press 48 48 4' in logs['P'].read_text(), 5)
        except AssertionError:
            print(f"FAIL: X hangs, ctrl-click at 48,48 in P: {[logs[n].read_text().splitlines()[-2:] for n in 'PQ']}", file=sys.stderr)
            good = False
    server = stop_x(.6)
    ipc('node', nodes['P'], '-s', nodes['Q'])
    before = logs['W'].read_text().count('press ')
    click_at('P')
    if dies:
        os.kill(server, signal.SIGKILL)
        session.wait(lambda: not {'P', 'Q'} & set(windows()))
    click_at('shale-contract-test')
    try:
        wait_until(lambda: logs['W'].read_text().count('press ') > before, .4)
    except AssertionError:
        print(f'FAIL: X hangs or dies ({dies}): the Wayland window gets no click', file=sys.stderr)
        good = False
    wayland.kill()
    session.wait(lambda: 'shale-contract-test' not in windows())
    del logs['W']
    if not dies:
        time.sleep(.6)
        close(clients)
    return good


def below_closed():
    """A Wayland window below an X11 float that closes gets the next click (shale-9l1)."""
    client, logs['W'] = session.start([session.env['HEADLESS_CLIENT_BIN']], 'W', extra={'SHALE_HEADLESS_POINTER': 'click'})
    session.wait(lambda: 'shale-contract-test' in windows())
    floating = {'P': spawn('P')}
    place('P', 200, 200, 300, 200)
    session.wait(lambda: [e for e in logs['W'].read_text().split() if e in ('enter', 'leave')][-1:] == ['leave'])
    time.sleep(.3)  # P has drawn its size: no lookup is due any more
    close(floating)
    try:
        good = still_click(['W']) == ['W']
    except AssertionError:
        good = False
        print('FAIL: the window below a closed X11 float gets no click', file=sys.stderr)
    client.kill()
    session.wait(lambda: 'shale-contract-test' not in windows())
    del logs['W']
    return good


def over_fullscreen():
    """A new window waits under a fullscreen one, and one that opens fullscreen is in front with the focus
    (shale-059y)."""
    clients, good = {'P': spawn('P')}, True
    ipc('node', nodes['P'], '-t', 'fullscreen')
    for name, steps, want in (('Q', (), 'P'), ('R', ('fullscreen',), 'R'), ('S', ('fullscreen',), 'S')):
        clients[name] = spawn(name, steps=steps, late=name == 'S')  # shale-vbpt
        try:
            wait_until(lambda: [n for n, w in windows().items() if w['focused']] == [want], 2)
        except AssertionError:
            print(f'FAIL: {name} opens over a fullscreen window: {windows()}', file=sys.stderr)
            good = False
    close(clients)
    return good


def maximizes():
    """An X11 window that asks for maximize stays tiled, before and after its map. A floating one gets it, until
    the user sets a state (shale-qxry)."""
    clients = {'P': spawn('P')}
    go = [os.path.join(session.env['XDG_RUNTIME_DIR'], name) for name in ('go-1', 'go-2')]
    client, log = session.start(
        [session.env['X11_CLIENT_BIN'], 'name', 'Q', 'maximized', 'map', 'maximized-is', 'off', 'maximize', 'name',
         'Q2', 'maximized-is', 'off', 'wait-file', go[0], 'maximize', 'maximized-is', 'on', 'wait-file', go[1],
         'maximized-is', 'off', 'press'], 'Q')

    def box():
        return tuple(windows()['Q2']['rectangle'].values())
    try:
        session.wait(lambda: 'Q2' in windows())  # it is after the requests
        tile = (640, 0, 640, 720)
        for steps, state, want in ((2, None, tile), (3, 'floating', (0, 0, WIDTH, HEIGHT)), (4, 'tiled', tile)):
            if state:
                ipc('node', windows()['Q2']['id'], '-t', state)
                open(go[steps - 3], 'w').close()
            session.wait(lambda: log.read_text().count('step maximized-is') == steps)
            assert box() == want, (state, box())
        good = True
    except AssertionError as error:
        print(f'FAIL: an X11 window that maximizes itself: {error} {log.read_text()}', file=sys.stderr)
        good = False
    client.kill()
    session.wait(lambda: not {'Q', 'Q2'} & set(windows()))
    close(clients)
    return good


def menu_gone():
    """An X11 menu had the keyboard and closes while a launcher has it: the launcher must not give the
    keyboard back to the menu (shale-wkqx). The sanitizer build finds the read of the freed window."""
    ipc('rule', '-a', 'XStep', 'focus=on')
    menu, log = session.start([session.env['X11_CLIENT_BIN'], 'override-redirect', 'on', 'map', 'press'], 'menu')
    session.wait(lambda: 'step map' in log.read_text())
    time.sleep(.3)
    launcher, log = session.start([session.env['LAYER_SHELL_CLIENT_BIN']], 'launcher', extra={'SHALE_LAYER_KEYBOARD': '1'})
    session.wait(lambda: 'mapped' in log.read_text())
    menu.kill()
    menu.wait()
    time.sleep(.3)
    launcher.kill()
    launcher.wait()
    ipc('rule', '-r', 'all')


def place(name, x, y, width, height):
    """Makes the window a float with this content box."""
    ipc('node', nodes[name], '-t', 'floating')
    box = windows()[name]['rectangle']
    ipc('node', nodes[name], '-v', x - box['x'], y - box['y'])
    ipc('node', nodes[name], '-z', 'right', width - box['width'], 0)
    ipc('node', nodes[name], '-z', 'bottom', 0, height - box['height'])


def differences():
    """The points where the window on the screen is not the top X window."""
    image = session.capture('stack')
    out = subprocess.check_output([session.env['X11_CLIENT_BIN'], 'stack'], env=session.env, text=True)
    stack = [line.split()[1:] for line in out.splitlines() if line.startswith('stack')]
    stack = [(xids[xid], *map(int, box)) for xid, *box in stack if xid in xids]
    names, wrong = {color: name for name, color in colors.items()}, []
    for x in range(15, WIDTH, 30):
        for y in range(15, HEIGHT, 30):
            seen = names.get(image.getpixel((x, y)))
            top = [name for name, bx, by, bw, bh in stack if bx <= x < bx + bw and by <= y < by + bh]
            if seen and top[-1:] != [seen]:
                wrong.append((x, y, seen, top[-1:]))
    return wrong


def same_order(what):
    last = []
    try:
        wait_until(lambda: last.append(differences()) or not last[-1], 2)
    except AssertionError:
        print('FAIL: %s: %d points differ, x, y, on the screen, in X: %s' %
              (what, len(last[-1]), last[-1][:3]), file=sys.stderr)
        return False
    return True


def click(what, name, x, y):
    """A click at x, y gets to the window."""
    before = {n: log.read_text().count('press ') for n, log in logs.items()}
    session.input(f'move {x} {y} {WIDTH} {HEIGHT}')
    session.input('button 1', settle=0)
    session.input('button 0', settle=0)

    def got():
        return [n for n, log in logs.items() if log.read_text().count('press ') > before[n]]
    wait_until(got, 5, what)
    if got() != [name]:
        print(f'FAIL: {what}: the click went to {got()}, not to {name}', file=sys.stderr)
    return got() == [name]


def step(rng):
    name = rng.choice(list(nodes))
    node = ('node', nodes[name])
    # hidden=off also shows a window of a hidden desktop, with an old buffer: not for this test.
    shown = windows()[name]['desktop']['name'] == session.ipc('query', '-d', 'focused', '-D').strip()
    return rng.choice((
        (*node, '-f'), (*node, '-f'),
        (*node, '-v', rng.randrange(-200, 200), rng.randrange(-150, 150)),
        (*node, '-z', rng.choice(('left', 'right')), rng.randrange(-90, 90), 0),
        (*node, '-l', rng.choice(('below', 'normal', 'above'))),
        (*node, '-t', rng.choice(('floating', 'floating', 'tiled', 'fullscreen'))),
        (*node, '-g', 'hidden') if shown else (*node, '-f'),
        (*node, '-d', rng.choice(('one', 'two'))),
        ('desktop', '-f', rng.choice(('one', 'one', 'two'))),
    ))


def cases():
    ok = True
    for case in fades, below_closed, over_fullscreen, maximizes, slides, animated, undrawn, behind:
        ok &= case()
    menu_gone()
    return ok


def walk():
    """A random walk; X and the screen have the windows in the same order after each step."""
    ok = True
    for title in 'TNDA':
        spawn(title)
    place('D', 540, 400, 200, 150)
    place('A', 540, 100, 200, 150)
    ipc('node', nodes['D'], '-v', 20, 0)
    ipc('node', nodes['T'], '-z', 'right', -30, 0)
    ipc('node', nodes['A'], '-f')
    ok &= click('a float over two tiles', 'A', 570, 170)
    ok &= same_order('a float over two tiles')
    # C covers B and the window above, B does not touch that window.
    spawn('B')
    spawn('C')
    place('B', 100, 300, 200, 200)
    place('C', 200, 300, 300, 200)
    ipc('node', nodes['A'], '-l', 'above')
    place('A', 450, 300, 200, 150)
    ipc('node', nodes['B'], '-f')
    ipc('node', nodes['C'], '-f')
    ok &= click('a float under a window above', 'C', 250, 400)
    ok &= same_order('a float under a window above')
    rng = random.Random(SEED)
    wrong = 0
    for i in range(STEPS):
        command = step(rng)
        ipc(*command)
        wrong += not same_order(f'step {i}: {" ".join(map(str, command))}')
    print(f'random walk, seed {SEED}: {wrong} of {STEPS} steps wrong')
    for title in list(logs):
        logs.pop(title)
    return behind(dies=True) and ok and not wrong


PARTS = {'swaps': lambda: swaps(SWAPS or 200), 'cases': cases, 'walk': walk}  # each one is a test of its own
with session:
    ipc('monitor', '-d', 'one', 'two')
    assert PARTS[sys.argv[1]]()
