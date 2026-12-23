#!/usr/bin/env python3
"""What happens on one screen draws no frame on the others (shale-uhce.3)."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Session  # noqa: E402

RULES = ''.join(f'rule("{screen}{i}", {{desktop = "{screen}"}})\n' for screen in 'abc' for i in range(5))
RULES += ''.join(f'rule("{screen}{i}", {{state = "floating"}})\n' for screen in 'abc' for i in (2, 3))
# Long enough for many frames on a busy machine. animation.resize does nothing here: the profile has its own time.
ANIMATION = 'config("animation.profile", "skippy")\nprofile("skippy", {geometry = {duration_ms = 500}})\n'
# On the screen beside it, an animation draws no frame of its own steps, about 30. What can reach over the edge is
# its start, its end, and each commit of a client: wlroots sets the size back until shale scales it again. The most
# commits are 4, when a window opens: two of the new one, and one of each tile that makes room.
BESIDE = 1 + 1 + 4
CHANGES = {  # on the first screen: the least and the most frames that it draws, and the command
    'the focus goes to another tile': (1, 9, 'node', 'a1', '-f'),
    'the focus goes to the window that has it': (0, 0, 'node', 'a1', '-f'),
    'the focus goes to a floating window': (1, 9, 'node', 'a2', '-f'),
    'the focus goes to a floating window that lies below another': (1, 9, 'node', 'a3', '-f'),
    'the focus goes back to a tile': (1, 9, 'node', 'a0', '-f'),
    # Most steps change no pixel, and no frame brings the next one: without the timer for it, 3 to 8 frames.
    'an edge moves by 24 pixels': (12, 99, 'node', 'a0', '-z', 'right', '24', '0'),
    'the tiles swap': (6, 99, 'node', 'a0', '-s', 'a1'),
    'a window floats': (6, 99, 'node', 'a1', '-t', 'floating'),
    'it is a tile again': (6, 99, 'node', 'a1', '-t', 'tiled'),
    'a window opens': (6, 99, 'open', 'a4'),
    'a window closes': (6, 99, 'close', 'a4'),
}

with Session('config("blur.enabled", true)\nconfig("opacity.default", 0.9)\n' + ANIMATION + RULES, WLR_HEADLESS_OUTPUTS='3') as session:
    for i, screen in enumerate('abc', 1):
        session.ipc('monitor', f'HEADLESS-{i}', '-d', screen)
    client = session.client()
    for screen in 'cba':
        for i in range(4):
            client('open', f'{screen}{i}')

    def frames():
        """Of each screen, once they stand still."""
        before = None
        while before != (before := session.query('--perf')['screens']):
            time.sleep(.2)
        return [before[f'HEADLESS-{i}']['frames_rendered'] for i in (1, 2, 3)]

    ids = {w['app_id']: w['id'] for w in session.query('--windows')}
    session.ipc('node', '-f', ids['a0'])
    wrong = []
    before = frames()
    for change, (least, most, verb, window, *args) in CHANGES.items():
        if verb == 'node':
            session.ipc('node', ids[window], *[ids.get(arg, arg) for arg in args])
        else:
            client(verb, window)
        now = frames()
        drawn = [a - b for a, b in zip(now, before)]
        before = now
        beside = BESIDE if least > 1 else 0
        if not least <= drawn[0] <= most or drawn[1] > beside or drawn[2]:
            wrong.append(f'{change}: the screens draw {drawn} frames, not {least} to {most}, {beside} and 0')
    # The close draws the screens once without the cards, and nothing after that.
    session.ipc('config', 'overview.animation', 'none')
    session.ipc('overview', 'open')
    before = frames()
    client('key', '1', '1')  # Escape
    client('key', '1', '0')
    end = time.monotonic() + HANG
    while 0 in (drawn := [now - then for now, then in zip(frames(), before)]) and time.monotonic() < end:
        pass
    if drawn != [1, 1, 1]:
        wrong.append(f'Escape in the overview: the screens draw {drawn} frames, not one each')
    assert not wrong, '\n'.join(wrong)
    client.kill()
