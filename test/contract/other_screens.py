#!/usr/bin/env python3
"""What happens on one screen draws no frame on the others (shale-uhce.3), and an animation goes on when a step
changes no pixel."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Session  # noqa: E402

RULES = ''.join(f'rule("{screen}{i}", {{desktop = "{screen}"}})\n' for screen in 'abc' for i in range(5))
RULES += ''.join(f'rule("{screen}{i}", {{state = "floating"}})\n' for screen in 'abc' for i in (2, 3))
PROFILE = 'config("animation.profile", "skippy")\nprofile("skippy", {geometry = {duration_ms = %d}})\n'
# On the screen beside it, an animation draws no frame of its own steps, about 30. What can reach over the edge is
# its start, its end, and each commit of a client: wlroots sets the size back until shale scales it again. The most
# commits are 4, when a window opens: two of the new one, and one of each tile that makes room.
BESIDE = 1 + 1 + 4
# An animation follows the clock: when a client gets no CPU, only the start and the end are left.
CHANGES = {  # on the first screen: the least and the most frames that it draws, and the command
    'the focus goes to another tile': (1, 9, 'node', 'a1', '-f'),
    'the focus goes to the window that has it': (0, 0, 'node', 'a1', '-f'),
    'the focus goes to a floating window': (1, 9, 'node', 'a2', '-f'),
    'the focus goes to a floating window that lies below another': (1, 9, 'node', 'a3', '-f'),
    'the focus goes back to a tile': (1, 9, 'node', 'a0', '-f'),
    'the tiles swap': (2, 99, 'node', 'a0', '-s', 'a1'),
    'a window floats': (2, 99, 'node', 'a1', '-t', 'floating'),
    'it is a tile again': (2, 99, 'node', 'a1', '-t', 'tiled'),
    'a window opens': (2, 99, 'open', 'a4'),
    'a window closes': (2, 99, 'close', 'a4'),
    'a setting without a picture': (0, 0, 'config', 'animation.resize', '100'),
    'a layout with the same sizes': (0, 0, 'config', 'window_gap', '0'),
}


def frames(session, still=.2):
    """Of each screen, once they stand still for so many seconds."""
    before = None
    while before != (before := session.query('--perf')['screens']):
        time.sleep(still)
    return [before[screen]['frames_rendered'] for screen in sorted(before)]


with Session('config("blur.enabled", true)\nconfig("opacity.default", 0.9)\n' + PROFILE % 500 + RULES, WLR_HEADLESS_OUTPUTS='3') as session:
    for i, screen in enumerate('abc', 1):
        session.ipc('monitor', f'HEADLESS-{i}', '-d', screen)
    client = session.client()
    for screen in 'cba':
        for i in range(4):
            client('open', f'{screen}{i}')

    ids = {w['app_id']: w['id'] for w in session.query('--windows')}
    session.ipc('node', '-f', ids['a0'])
    wrong = []
    before = frames(session, 1)  # a busy machine can stop in the middle of an opening
    for change, (least, most, verb, window, *args) in CHANGES.items():
        if verb in ('node', 'config'):
            session.ipc(verb, *[ids.get(arg, arg) for arg in (window, *args)])
        else:
            client(verb, window)
        now = frames(session)
        drawn = [a - b for a, b in zip(now, before)]
        before = now
        beside = BESIDE if least > 1 else 0
        if not least <= drawn[0] <= most or drawn[1] > beside or drawn[2]:
            wrong.append(f'{change}: the screens draw {drawn} frames, not {least} to {most}, {beside} and 0')
    # The close draws the screens once without the cards, and nothing after that.
    session.ipc('config', 'overview.animation', 'none')
    session.ipc('overview', 'open')
    before = frames(session)
    client('key', '1', '1')  # Escape
    client('key', '1', '0')
    end = time.monotonic() + HANG
    while 0 in (drawn := [now - then for now, then in zip(frames(session), before)]) and time.monotonic() < end:
        pass
    if drawn != [1, 1, 1]:
        wrong.append(f'Escape in the overview: the screens draw {drawn} frames, not one each')
    assert not wrong, '\n'.join(wrong)
    client.kill()

# An edge moves by a pixel each 50 ms: most steps change nothing, and no frame brings the next one. The timer for that
# makes a step each 4 ms: about 50 frames. Without it there are 3, and 16 with only the timer that looks each 200 ms.
# The screen is small and has no effects, so that a busy machine draws each pixel too.
with Session('monitor("HEADLESS-1", {mode = "640x360@60"})\n' + PROFILE % 2000) as session:
    client = session.client()
    for window in 'ab':
        client('open', window)
    before = frames(session, 1)
    ids = {w['app_id']: w['id'] for w in session.query('--windows')}
    session.ipc('node', ids['a'], '-z', 'right', '40', '0')
    time.sleep(2)
    drawn = frames(session)[0] - before[0]
    client.kill()
    assert drawn >= 25, f'an edge moves by 40 pixels in {drawn} frames'
