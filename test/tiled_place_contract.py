#!/usr/bin/env python3
"""A tiled window that was fullscreen or floating returns to its place in the tree (shale-4lg3), whatever
the other windows did in between. A | B over C on one output. Fullscreen keeps the space of the window,
floating gives it to the others."""
import json
import os
import signal
import subprocess
import tempfile
from desktop_session import headless_env, start_shale, wait_until, write_config

SCREEN = 1280 * 720
failures = []


def ipc(*args):
    result = subprocess.run([env['SHALEC_BIN'], *args], env=env, text=True, capture_output=True, timeout=5)
    assert result.returncode == 0, (args, result.stdout, result.stderr)
    return result.stdout


def windows():
    return {w['app_id']: w for w in json.loads(ipc('query', '--windows'))}


def layout():
    return {app: tuple(w['rectangle'].values()) for app, w in windows().items() if w['visible']}


def spawn(app, **extra):
    clients[app] = subprocess.Popen([env['HEADLESS_CLIENT_BIN']], env=env | {'SHALE_HEADLESS_APP_ID': app} | extra,
                                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    wait_until(lambda: app in windows(), 5, app)


def close(app):
    clients.pop(app).terminate()
    wait_until(lambda: app not in windows(), 5, app + ' closed')


def node(app, *args):
    ipc('node', windows()[app]['id'], *args)


def pointer(*lines):
    for line in lines:
        driver.stdin.write(line + '\n')
        driver.stdin.flush()
        assert driver.stdout.readline().strip() == 'done ' + line


def area(rects):
    return sum(r[2] * r[3] for r in rects)


def leaves(tree):
    if tree is None:
        return []
    if tree['type'] == 'leaf':
        return [tree['client'] and tree['client']['app_id']]
    return leaves(tree['first_child']) + leaves(tree['second_child'])


def check(what, got, want):
    if got != want:
        failures.append(f'{what}: {got}, want {want}')


def rotate_others():
    ipc('node', '-C', 'forward')


def open_close():
    spawn('D')
    close('D')


def away_and_back(app):
    node(app, '-d', 'two')
    node(app, '-d', 'one')


def preselect():
    node('C', '-p', 'west')
    node('B', '-f')


def swapped(rects):
    return rects | {'B': rects['C'], 'C': rects['B']}


def fresh(desktop='one'):
    """A | B over C on the desktop."""
    for app in list(clients):
        close(app)
    ipc('desktop', '-f', desktop)
    for app in 'ABC':
        spawn(app)
    rects = layout()
    assert rects['A'][2:] == (640, 720) and rects['C'][3] == 360, rects
    node('A', '-r', '0.4')  # not the ratio of a new split
    node('B', '-r', '0.7')
    return layout()


# What happens while the window is away, and what the layout is after its return.
BETWEEN = [
    ('A', 'nothing', lambda: None, lambda rects: rects),
    ('B', 'nothing', lambda: None, lambda rects: rects),
    ('C', 'nothing', lambda: None, lambda rects: rects),
    ('A', 'a window opens and closes', open_close, lambda rects: rects),
    ('B', 'a window opens and closes', open_close, lambda rects: rects),
    ('A', 'the others swap', lambda: ipc('node', windows()['B']['id'], '-s', windows()['C']['id']), swapped),
    ('A', 'the others rotate', rotate_others, swapped),
    ('A', 'the others move away and back', lambda: (away_and_back('B'), away_and_back('C')),
     lambda rects: {'A': rects['A']}),
    ('B', 'the sibling closes', lambda: close('C'),
     lambda rects: {'A': rects['A'], 'B': (*rects['B'][:3], 720)}),
    ('A', 'another desktop', lambda: (ipc('desktop', '-f', 'two'), ipc('desktop', '-f', 'one')), lambda rects: rects),
    ('A', 'monocle', lambda: (ipc('desktop', '-l', 'monocle'), ipc('desktop', '-l', 'tiled')), lambda rects: rects),
]

runtime = tempfile.TemporaryDirectory(prefix='shale-place-')
env = headless_env(runtime.name, WLR_HEADLESS_OUTPUTS='3', SHALE_HEADLESS_POINTER='click')
write_config(env, '''config("animation.profile", "none")
config("border_width", 0)
role("main", {identity = "unknown:unknown:HEADLESS-1"})
role("parks", {identity = "unknown:unknown:HEADLESS-2", policy = "park"})
role("collapses", {identity = "unknown:unknown:HEADLESS-3", policy = "collapse", fallback = "main"})
''')
clients = {}
server = start_shale(env, os.path.join(runtime.name, 'shale.log'))
# A client that takes the pointer waits for one.
driver = subprocess.Popen([env['INPUT_DRIVER_BIN']], env=env, text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
try:
    assert driver.stdout.readline().strip() == 'ready'
    ipc('monitor', '-f', 'HEADLESS-1')
    ipc('monitor', '-a', 'one', 'two')
    assert json.loads(ipc('query', '-M', '--json'))[1]['rectangle']['x'] == 1280
    for state in ('fullscreen', 'floating'):
        for app, name, action, after in BETWEEN:
            before = fresh()
            what = f'{app} {state}, {name}'
            node(app, '-t', state)
            others = {other: rect for other, rect in layout().items() if other != app}
            if state == 'fullscreen':
                check(what + ', the others', others, {o: before[o] for o in others})
            else:
                check(what + ', the area of the others', area(others.values()), SCREEN)
            check(what + ', query -N', len(ipc('query', '-N').split()), 3)
            check(what + ', query -T', leaves(json.loads(ipc('query', '-T'))['root']), sorted(set('ABC') - {app}))
            action()
            node(app, '-t', 'tiled')
            want = after(before)
            check(what, {o: r for o, r in layout().items() if o in want}, want)
            check(what + ', the area', area(layout().values()), SCREEN)

        # The window leaves for good: its space goes to the others.
        for name, action in (('closes', lambda: close('A')), ('moves', lambda: node('A', '-d', 'two')),
                             ('moves by pointer', lambda: node('A', '-v', '1280', '0')),
                             ('is a scratchpad', lambda: (node('A', '-f'), ipc('scratchpad', 'move', 'probe')))):
            if name == 'moves by pointer' and state == 'fullscreen':
                continue
            fresh()
            node('A', '-t', state)
            action()
            rects = {app: rect for app, rect in layout().items() if rect[0] < 1280}
            check(f'A {state} {name}, the area of the others', (sorted(rects), area(rects.values())), (['B', 'C'], SCREEN))
            if name.startswith('moves'):  # it is a new window there
                node('A', '-t', 'tiled')
                node('A', '-d', 'one')
                check(f'A {state} moves and returns, the area', area(layout().values()), SCREEN)

        # A preselection beside the place stays, and takes the next window.
        before = fresh()
        node('B', '-t', state)
        node('C', '-p', 'west')
        node('B', '-t', 'tiled')
        check(f'B {state}, preselection', {o: r for o, r in layout().items() if o != 'C'}, {o: before[o] for o in 'AB'})
        node('C', '-f')
        spawn('D')
        rects = layout()
        check(f'B {state}, preselection taken', (rects['B'], rects['D'][0] < rects['C'][0], area(rects.values())),
              (before['B'], True, SCREEN))

    # The monitor of its desktop goes and comes back: the tree stays, and the window returns to its place.
    for output in ('HEADLESS-2', 'HEADLESS-3'):
        ipc('monitor', output, '-a', 'on ' + output)
        for state in ('fullscreen', 'floating'):
            before = fresh('on ' + output)
            node('B', '-t', state)
            ipc('monitor', output, '--enabled', 'false')
            ipc('monitor', output, '--enabled', 'true')
            wait_until(lambda: windows()['B']['visible'] or ipc('desktop', '-f', 'on ' + output), 5, output)
            node('B', '-t', 'tiled')
            rects = layout()
            before, rects = ({app: (x - at['A'][0], *rest) for app, (x, *rest) in at.items()} for at in (before, rects))
            check(f'B {state}, {output} was away', rects, before)  # the monitor can be at another place

    # C floats, so B has only a place beside it: commands on B go to the split that shows, A | B.
    for app, args, want in (('B', ('-r', '0.3'), (0, 384)), ('B', ('-z', 'left', '-128', '0'), (0, 384)),
                            ('B', ('-F', 'vertical'), (768, 512)), ('B', ('-v', 'west'), (512, 768)),
                            ('A', ('-v', 'east'), (512, 768)), ('root', ('-B',), (0, 640))):
        before = fresh()
        node('C', '-t', 'floating')
        ids = {a: w['id'] for a, w in windows().items()} | {'root': json.loads(ipc('query', '-T'))['root']['id']}
        ipc('node', ids[app], *args)
        rects = layout()
        check(f'{args} beside a place', (rects['A'][0], rects['A'][2]), want)
        node('C', '-t', 'tiled')
        check(f'{args} beside a place, C is back', layout()['C'][1], before['C'][1])
    fresh()
    ipc('config', 'window_gap', '10')
    node('C', '-t', 'floating')
    result = subprocess.run([env['SHALEC_BIN'], 'node', windows()['B']['id'], '-z', 'bottom', '0', '-40'], env=env,
                            capture_output=True, timeout=5)
    check('a boundary with a place', result.returncode != 0, True)
    ipc('config', 'window_gap', '0')

    # A pointer resize ends when its window leaves: it does not change the ratio of the place.
    ipc('config', 'pointer_action1', 'resize_side')
    for state in ('fullscreen', 'floating', None):  # None: it closes
        for app, gone in (('A', None), ('B', 'C')) if state else (('B', 'C'),):  # the split of B is A | B
            before = fresh()
            if gone:
                node(gone, '-t', 'floating')
            x = 500 if app == 'A' else 530
            pointer(f'move {x} 100 3840 720', 'modifiers 64', 'button 1', f'move {x + 40} 100 3840 720')
            wait_until(lambda: layout()['A'][2] != before['A'][2], 5, lambda: f'the resize of {app}, {layout()}, was {before}')
            width = layout()['A'][2]
            node(app, '-t', state) if state else close(app)
            pointer(f'move {x + 200} 100 3840 720', 'button 0', 'modifiers 0')
            node(app if state else gone, '-t', 'tiled')
            check(f'{app} {state or "closed"} during a resize', layout()['A'][2], width)

    # B is larger now and has not drawn yet, so it is in the middle of its box. A press beside its picture is a
    # press on B, for the focus and for a resize.
    for state in ('tiled', 'floating'):
        fresh()
        os.kill(clients['B'].pid, signal.SIGSTOP)
        node('C', '-t', 'floating')
        node('C', '-v', '0', '200')
        if state == 'floating':
            node('A', '-d', 'two')
            node('B', '-t', 'floating')
            node('B', '-z', 'bottom', '0', '200')
        node('B', '-f')
        left, top, *_ = layout()['B']
        for lines in ((), ('modifiers 64',)):
            node('C', '-f')
            pointer(f'move {left + 8} {top + 18} 3840 720', *lines, 'button 1')
            check(f'a press beside {state} B, focus', windows()['B']['focused'], True)
            pointer(f'move {left + 48} {top + 18} 3840 720', 'button 0', 'modifiers 0')
        check(f'a resize beside {state} B', layout()['B'][0], left + 40)
        os.kill(clients['B'].pid, signal.SIGCONT)

    # A desktop with only places is empty: a new window gets all of it.
    for app in list(clients):
        close(app)
    spawn('A')
    node('A', '-t', 'floating')
    check('only a place, query -T', json.loads(ipc('query', '-T'))['root'], None)
    spawn('B')
    check('only a place, a new window', layout()['B'], (0, 0, 1280, 720))
    node('A', '-t', 'tiled')
    check('only a place, both', area(layout().values()), SCREEN)
    close('B')
    ipc('desktop', '--add-void')
    node('A', '-t', 'floating')
    spawn('B')
    check('a void and a place, a new window', layout()['B'], (0, 0, 1280, 720))
    close('B')
    node('A', '-t', 'tiled')
    node('A', '-t', 'fullscreen')
    ipc('desktop', '-R')
    spawn('B')
    node('A', '-t', 'tiled')
    check('a void beside a fullscreen window, a new window', area(layout().values()), SCREEN)
    assert server.poll() is None
finally:
    for client in clients.values():
        client.kill()  # a stopped client does not end by a SIGTERM
    for process in (*clients.values(), driver, server):
        process.terminate()
        process.wait(10)
    log = open(os.path.join(runtime.name, 'shale.log')).read()
    runtime.cleanup()
assert 'model:' not in log, log[-3000:]
assert not failures, '\n'.join(failures)
print('tiled place OK')
