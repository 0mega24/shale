#!/usr/bin/env python3
"""A window that moves under a still pointer gets the next click at the right point (shale-6lb).

A fills the left half, B and C share the right one. The clients draw at the size they
get. Each case puts the pointer at a place, changes the geometry and clicks without a motion, first
without and then with an animation.
"""
import json
import sys
import time
from desktop_session import DesktopSession, wait_until

WIDTH, HEIGHT = 1280, 720
BORDER = 2
session = DesktopSession('config("border_width", %d)\nconfig("window_gap", 0)\n'
                         'config("focus_follows_pointer", true)\n'
                         'profile("still", {geometry = {duration_ms = 0}, open = {duration_ms = 0}, '
                         'hide = {duration_ms = 0}, show = {duration_ms = 0}, close = {duration_ms = 0}})\n'
                         'profile("moving", {geometry = {duration_ms = 100}})\n'
                         'profile("stands", {show = {duration_ms = 600000, offset_dx = 60, tracks = {"opacity", "scale", "offset"}},'
                         ' hide = {duration_ms = 0}})\n'
                         'config("animation.profile", "still")\n' % BORDER)
session.env.update(WLR_HEADLESS_OUTPUTS='1', SHALE_HEADLESS_POINTER='click')
logs, failures = {}, []


def windows():
    return {w['app_id']: w for w in json.loads(session.ipc('query', '--windows'))}


def focused():
    return next((app for app, w in windows().items() if w['focused']), None)


def spawn(app, **extra):
    _, logs[app] = session.start([session.env['HEADLESS_CLIENT_BIN']], app,
                                 extra={'SHALE_HEADLESS_APP_ID': app, **extra})
    session.wait(lambda: focused() == app and drawn())


def node(app, *args):
    session.ipc('node', windows()[app]['id'], *args)


def border(window):
    return 0 if window['state'] == 'fullscreen' else BORDER


def drawn():
    """Whether each client has drawn at the size of its box."""
    for app, w in windows().items():
        size = 'size %d %d' % tuple(w['rectangle'][k] - 2 * border(w) for k in ('width', 'height'))
        if size != next((line for line in reversed(logs[app].read_text().splitlines())
                         if line.startswith('size')), None):
            return False
    return True


def move(x, y):
    session.input(f'move {x} {y} {WIDTH} {HEIGHT}')


def presses():
    return [app + line[5:] for app, log in logs.items() for line in log.read_text().splitlines()
            if line.startswith('press')]


def window_at(x, y):
    """The top window at x, y and the place in its content."""
    for state in ('fullscreen', 'floating', 'tiled'):
        for app, w in windows().items():
            box = w['rectangle']
            if (w['visible'] and w['state'] == state and 0 <= x - box['x'] < box['width']
                    and 0 <= y - box['y'] < box['height']):
                return f"{app} {x - box['x'] - border(w)} {y - box['y'] - border(w)}"
    raise AssertionError((x, y, windows()))


def click(what, x, y):
    """A click at the still pointer, which is at x, y, lands in the window that is there."""
    want, old = window_at(x, y), presses()
    session.input('button 1', settle=0)
    session.input('button 0', settle=0)
    try:
        wait_until(lambda: len(presses()) > len(old), 2)
    except AssertionError:
        pass
    got = presses()
    for press in old:
        got.remove(press)
    if got != [want]:
        failures.append(what)
        print(f'FAIL: {what}: the click went to {got}, not to {want}', file=sys.stderr)


def events(app):
    """The enter, leave, locked and unlocked events of a client."""
    return [line for line in logs[app].read_text().splitlines()
            if line in ('enter', 'leave', 'locked', 'unlocked')]


def stays(what, app, change, duration):
    """The pointer is inside the window before and after: the client sees no enter or leave."""
    before = events(app)
    change()
    session.wait(drawn)
    time.sleep(duration * 3 + .1)
    if events(app) != before:
        failures.append(what)
        print(f'FAIL: {what}: {app} got {events(app)[len(before):]}', file=sys.stderr)


def beside(app, action):
    """A new window N takes the focus, and with it the lock of the app; both come back."""
    spawn('N')
    if action == 'lock':
        wait_until(lambda: events(app)[-1] == 'unlocked', desc='the end of the lock with the focus')
    node(app, '-f')
    wait_until(lambda: events(app)[-1] == ('locked' if action == 'lock' else 'enter'), desc=app)


# What changes, the place of the pointer, the change.
CASES = (
    ('ratio', (700, 100), lambda: node('A', '-r', '0.6')),
    ('ratio back', (700, 100), lambda: node('A', '-r', '0.5')),
    ('tiled resize', (600, 100), lambda: node('A', '-z', 'right', '-100', '0')),
    ('circulate', (900, 500), lambda: node('A', '-C', 'forward')),
    ('circulate back', (900, 500), lambda: node('A', '-C', 'backward')),
    ('flip', (300, 100), lambda: node('A', '-F', 'vertical')),
    ('flip back', (300, 100), lambda: node('A', '-F', 'vertical')),
    ('swap', (300, 100), lambda: node('A', '-s', windows()['C']['id'])),
    ('swap back', (300, 100), lambda: node('C', '-s', windows()['A']['id'])),
    ('gap', (300, 100), lambda: session.ipc('config', 'window_gap', '40')),
    ('no gap', (300, 100), lambda: session.ipc('config', 'window_gap', '0')),
    ('floating', (900, 500), lambda: node('C', '-t', 'floating')),
    ('floating move', (900, 500), lambda: node('C', '-v', '30', '20')),
    ('floating resize', (900, 500), lambda: node('C', '-z', 'left', '-50', '0')),
    ('tiled', (900, 500), lambda: node('C', '-t', 'tiled')),
    ('fullscreen', (900, 500), lambda: node('C', '-t', 'fullscreen')),
    ('end of fullscreen', (900, 500), lambda: node('C', '-t', 'tiled')),
)


def open_tiles():
    move(5, 5)
    for name in 'ABC':
        spawn(name)


def changes():
    open_tiles()
    for profile, duration in (('still', 0), ('moving', .1)):
        session.ipc('config', 'animation.profile', profile)
        for what, (px, py), change in CASES:
            what = f'{what}, profile {profile}'
            move(px, py)
            focus, before = focused(), window_at(px, py)
            change()
            session.wait(drawn)
            time.sleep(duration * 3)  # the end of an animation has no observable state
            assert window_at(px, py) != before, what
            if focused() != focus:
                failures.append(what)
                print(f'FAIL: {what}: the focus went from {focus} to {focused()}', file=sys.stderr)
            click(what, px, py)


def under_the_pointer():
    """The pointer is near the left edge, where the old content of a grown window does not reach."""
    move(60, 100)
    for app, action in (('P', 'click'), ('L', 'lock')):
        spawn(app, SHALE_HEADLESS_POINTER=action)
        wait_until(lambda: ('locked' if action == 'lock' else 'enter') in events(app), desc=app)
        for profile, duration in (('still', 0), ('moving', .1)):
            session.ipc('config', 'animation.profile', profile)
            beside(app, action)
            for ratio in ('0.8', '0.3', '0.5'):
                stays(f'{app} at ratio {ratio}, profile {profile}', app,
                      lambda: node(app, '-r', ratio), duration)
            stays(f'{app} without its neighbour, profile {profile}', app,
                  lambda: (session.ipc('node', windows()['N']['id'], '-c'),
                           session.wait(lambda: 'N' not in windows())), duration)
            beside(app, action)
            # A float over the tile of N, with the pointer near its corner.
            node(app, '-t', 'floating')
            box = windows()[app]['rectangle']
            node(app, '-v', str(50 - box['x']), str(90 - box['y']))
            wait_until(lambda: events(app)[-1] == ('locked' if action == 'lock' else 'enter') and drawn(), desc=app)
            time.sleep(duration * 3)
            for state in ('fullscreen', 'floating'):
                stays(f'{app} to {state}, profile {profile}', app, lambda: node(app, '-t', state), duration)
            node('N', '-c')
            node(app, '-t', 'tiled')
            session.wait(lambda: 'N' not in windows() and drawn())
            time.sleep(duration * 3)
        session.ipc('config', 'animation.profile', 'still')
        node(app, '-c')
        session.wait(lambda: app not in windows())


def clicks():
    open_tiles()
    node('C', '-c')
    session.wait(lambda: 'C' not in windows() and drawn())
    node('A', '-r', '0.5')
    session.wait(drawn)
    # Super-drag A to the center of B: they swap when the button goes up.
    move(320, 360)
    session.input('modifiers 64')  # Super
    session.input('button 1')
    move(800, 300)
    move(960, 360)
    session.input('button 0')
    session.input('modifiers 0')
    session.wait(lambda: windows()['A']['rectangle']['x'] >= 640 and drawn())
    click('swap by the pointer', 960, 360)

    # shale-9l1: the lookup also runs when a floating window closes, and when the Overview closes.
    session.ipc('rule', '-a', 'F', 'state=floating')
    move(900, 360)
    spawn('F')
    session.wait(lambda: 'enter' in events('F'))
    node('F', '-c')
    session.wait(lambda: 'F' not in windows())
    click('close of a floating window', 900, 360)
    for what, ratio in (('the Overview', '0.5'), ('a change behind the Overview', '0.8')):
        session.ipc('overview', 'open')
        time.sleep(.4)  # the open and close animation (~200 ms) has no observable state
        node('A', '-r', ratio)
        session.ipc('overview', 'close')
        time.sleep(.4)
        session.wait(drawn)
        click(what, 900, 360)
    node('A', '-r', '0.5')
    session.wait(drawn)

    session.ipc('rule', '-a', 'R', 'state=floating')
    session.ipc('rule', '-a', 'M', 'state=floating')
    # Each press on R starts a resize of its bottom right corner, which the release ends.
    spawn('R', SHALE_HEADLESS_POINTER='resize')
    box = windows()['R']['rectangle']
    move(box['x'] + 100, box['y'] + 100)
    session.input('button 1')
    move(box['x'] + 60, box['y'] + 70)
    session.input('button 0')
    session.wait(lambda: windows()['R']['rectangle'] != box and drawn())
    click('resize by the pointer', box['x'] + 60, box['y'] + 70)
    node('R', '-g', 'hidden=on')
    # Each press on M also maximizes or restores it.
    move(900, 500)
    spawn('M', SHALE_HEADLESS_POINTER='maximize')
    for what in ('before maximize', 'maximize', 'restore'):
        session.wait(drawn)
        box = windows()['M']['rectangle']
        click(what, 900, 500)
        session.wait(lambda: windows()['M']['rectangle'] != box)

    # A desktop slides in: a click in the animation is for its window, not for the one that leaves.
    session.ipc('config', 'animation.profile', 'still')
    session.ipc('monitor', 'HEADLESS-1', '-a', 'two')
    session.ipc('desktop', '-f', 'two')
    move(900, 500)
    spawn('S')
    session.ipc('desktop', '-f', 'Desktop')
    session.ipc('config', 'animation.profile', 'stands')
    old = len(presses())
    session.ipc('desktop', '-f', 'two')
    time.sleep(.2)  # the slide has drawn a frame
    session.input('button 1')
    session.input('button 0')
    if [press.split()[0] for press in presses()[old:]] != ['S']:
        failures.append('slide')
        print(f'FAIL: slide: the click went to {presses()[old:]}, not to S', file=sys.stderr)
    session.ipc('config', 'animation.profile', 'still')
    session.ipc('desktop', '-f', 'Desktop')

    # Clicks in the animations: the window that gets a press also gets its release.
    node('M', '-c')
    session.wait(lambda: 'M' not in windows())
    session.ipc('config', 'animation.profile', 'moving')
    move(600, 100)
    before, seen = len(presses()), []
    for i in range(120):
        seen.append(len(presses()) - before)
        session.ipc('node', windows()['A']['id'], '-r', '0.4' if i % 2 else '0.6')
        session.input('button 1', settle=0)
        session.input('button 0', settle=0)
    time.sleep(.3)
    counts = {app: [log.read_text().split().count(event) for event in ('press', 'release')]
              for app, log in logs.items()}
    if len(presses()) != before + 120 or any(press != release for press, release in counts.values()):
        failures.append('fast clicks')
        first = len(presses()) - before
        time.sleep(3)  # a late click comes, a lost one does not
        print(f'FAIL: fast clicks: {first} of 120, 3 s later {len(presses()) - before}, presses and releases {counts}, '
              f'missing from about click {[max(i for i, n in enumerate(seen) if i - n <= k) for k in range(120 - first)]}',
              file=sys.stderr)


PARTS = {part.__name__: part for part in (changes, under_the_pointer, clicks)}  # each one is a test of its own
with session:
    PARTS[sys.argv[1]]()
if failures:
    sys.exit(1)
print(sys.argv[1] + ': all checks passed')
