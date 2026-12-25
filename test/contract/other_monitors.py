#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""What happens on one monitor draws no frame on the others, and an animation goes on when a step
changes no pixel. A window is told its size when it has to change it, and only then."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Session  # noqa: E402

RULES = ''.join(f'rule("{monitor}{i}", {{workspace = "{monitor}"}})\n' for monitor in 'abc' for i in range(5))
RULES += ''.join(f'rule("{monitor}{i}", {{state = "floating"}})\n' for monitor in 'abc' for i in (2, 3))
RULES += ''.join(f'workspace("{monitor}", {{"HEADLESS-{i}"}})\n' for i, monitor in enumerate('abc', 1))
PROFILE = 'config("animation.profile", "quick")\nanimation("quick", {geometry = {duration_ms = %d}})\n'
# On the monitor beside it, an animation draws no frame of its own steps, about 30. What can reach over the edge is
# its start, its end, and each commit of a client: wlroots sets the size back until shale scales it again. The most
# commits are 4, when a window opens: two of the new one, and one of each tile that makes room.
BESIDE = 1 + 1 + 4
# An animation follows the clock: when a client gets no CPU, only the start and the end are left.
CHANGES = {  # on the first monitor: the least and the most frames that it draws, and the command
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
    'a setting without a picture': (0, 0, 'config', 'zoom.curve', 'linear'),
    'a layout with the same sizes': (0, 0, 'config', 'outer_gap', '0'),
}


def frames(session, still=.2):
    """Of each monitor, once they stand still for so many seconds."""
    before = None
    while before != (before := session.query('--perf')['monitors']):
        time.sleep(still)
    return [before[monitor]['frames_rendered'] for monitor in sorted(before)]


with Session('config("blur.enabled", true)\nconfig("opacity.default", 0.9)\n' + PROFILE % 500 + RULES, WLR_HEADLESS_OUTPUTS='3') as session:
    client = session.client()
    for monitor in 'cba':
        for i in range(4):
            client('open', f'{monitor}{i}')

    ids = {w['app_id']: w['id'] for w in session.state().listed()}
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
            wrong.append(f'{change}: the monitors draw {drawn} frames, not {least} to {most}, {beside} and 0')
    # The close draws the monitors once without the cards, and nothing after that.
    session.ipc('config', 'overview.animation', 'none')
    session.ipc('overview', 'open')
    before = frames(session)
    client('key', '1', '1')  # Escape
    client('key', '1', '0')
    end = time.monotonic() + HANG
    while 0 in [now - then for now, then in zip(frames(session), before)] and time.monotonic() < end:
        pass
    drawn = [now - then for now, then in zip(frames(session), before)]  # one look can take that time
    if drawn != [1, 1, 1]:
        wrong.append(f'Escape in the overview: the monitors draw {drawn} frames, not one each')
    assert not wrong, '\n'.join(wrong)
    client.kill()

# A window that left the size that it was told, by itself, is told again when shale wants that size.
AGAIN = {  # the state of the window, and what gives it its size back
    'a floating window': ('floating', ['node w -v LEFT UP', 'node w -z right WIDTH 0', 'node w -z bottom 0 HEIGHT']),
    'a tile, in a layout with the same tile': ('tiled', ['subspace -l monocle']),
    'a tile that floats in the same box': ('tiled', ['node w -t floating']),
    'in the scratchpad': ('scratchpad', ['scratchpad toggle w', 'scratchpad toggle w']),
}
FULL = 'config("borderless_monocle", false)\nconfig("floating.width_ratio", 1)\nconfig("floating.height_ratio", 1)\n'
for case, (state, back) in AGAIN.items():
    with Session(FULL + f'rule("w", {{state = "{state}"}})\n') as session:
        client = session.client()

        def size():
            """In the picture: no query knows a window in the scratchpad."""
            frames(session, .1)
            width, _, pixels = session.capture()
            inside = [i // 3 for i in range(0, len(pixels), 3) if pixels[i:i + 3] == b'\x80\x80\x80']
            return [inside[-1] % width - inside[0] % width + 1, inside[-1] // width - inside[0] // width + 1]
        client('open', 'w')
        if state == 'scratchpad':
            session.ipc('scratchpad', 'toggle', 'w')
        first = size()
        client('size', 'w', '400', '300')
        left = size()
        assert left == [400, 300] != first, f'{case}: from {first} to {left}'
        width, height = first[0] - left[0], first[1] - left[1]
        words = {'LEFT': str(-width//2), 'UP': str(-height//2), 'WIDTH': str(width), 'HEIGHT': str(height)}
        words |= {'w': w['id'] for w in session.state().listed()}  # noqa: B035
        for command in back:
            session.ipc(*[words.get(word, word) for word in command.split()])
        now = size()
        client.kill()
        assert now == first, f'{case}: from {first} to {left} by itself, and then {now}'

# An edge moves by a pixel each 50 ms: most steps change nothing, and no frame brings the next one. The timer for that
# makes a step each 4 ms: 47 to 56 frames. With only the timer that looks each 200 ms there are 20 to 27. A busy machine draws fewer,
# never more, so one good try of five is enough.
# The monitor is small and has no effects, so that a busy machine draws each pixel too.
with Session('monitor("HEADLESS-1", {mode = "640x360@60"})\n' + PROFILE % 2000) as session:
    client = session.client()
    for window in 'ab':
        client('open', window)
    ids = {w['app_id']: w['id'] for w in session.state().listed()}
    drawn = []
    while not drawn or drawn[-1] <= 30 and len(drawn) < 5:
        before = frames(session, 1)
        session.ipc('node', ids['a'], '-z', 'right', '-40' if len(drawn) % 2 else '40', '0')
        time.sleep(2)
        drawn.append(frames(session)[0] - before[0])
    client.kill()
    assert drawn[-1] > 30, f'an edge moves by 40 pixels in {drawn} frames'
