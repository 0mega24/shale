#!/usr/bin/env python3
"""A client that changes a few pixels, as the cursor of a terminal does, makes shale draw only these, whatever
shale adds to its window (shale-uhce.9). The screen shows the change and nothing else moves."""
import sys
import time
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[1]/'support'), str(Path(__file__).resolve().parents[1])]
from desktop_session import capture  # noqa: E402
from session import Session  # noqa: E402

PLAIN = {'opacity': '1.0', 'corner': '0', 'border': '"off"'}
CASES = {  # the rule of the window beside PLAIN, how the client opens it, settings from here on
    'plain': ({}, [], {}),
    'with a border': ({'border': '"on"'}, [], {}),
    'with corners': ({'corner': '12'}, [], {}),
    'transparent': ({'opacity': '0.9'}, [], {}),
    'with a shadow of the client': ({'opacity': '0.9'}, ['shadow'], {}),
    'smaller than its tile': ({'opacity': '0.9', 'state': '"tiled"'}, ['fixed'], {}),
    'floating': ({'opacity': '0.9', 'corner': '12', 'border': '"on"', 'state': '"floating"'}, [], {}),
    'with blur': ({'opacity': '0.9', 'corner': '12', 'border': '"on"'}, [], {'blur.enabled': 'true'}),
}
RULES = ''.join('rule("w%d", {%s})\n' % (i, ', '.join(f'{k} = {v}' for k, v in (PLAIN | rule).items()))
                for i, (rule, _, _) in enumerate(CASES.values()))


def changed(before, after):
    """The box of the pixels that differ."""
    width, height, _ = before
    rows = [(y, a, b) for y in range(height)
            if (a := before[2][y*width*3:(y + 1)*width*3]) != (b := after[2][y*width*3:(y + 1)*width*3])]
    columns = {i // 3 for _, a, b in rows for i in range(width*3) if a[i] != b[i]}
    return (len(columns), len(rows)) if rows else (0, 0)


with Session(RULES) as session:
    client = session.client()

    def drawn():
        """The pixels that the screen drew, once it stands still."""
        before = None
        while before != (before := session.query('--perf')['damage_px']):
            time.sleep(.1)
        return before

    def change(verb, window):
        client(verb, window)
        session.wait(lambda: client.take(f'frame {window}'), f'the frame of {verb}')
        return drawn()

    wrong = []
    for i, (case, (_, how, settings)) in enumerate(CASES.items()):
        window = f'w{i}'
        for key, value in settings.items():
            session.ipc('config', key, value)
        client('open', window, *how)
        drawn()
        pixels = change('draw', window)
        pictures = [capture(session.env)]
        for _ in range(2):  # on and off again
            pixels = drawn()
            pixels = change('blink', window) - pixels
            print(f'{case}: {pixels} pixels', flush=True)
            if pixels > 10*18:  # a scaled edge reaches one pixel further
                wrong.append(f'{case}: shale draws {pixels} pixels for a change of 8x16')
            pictures.append(capture(session.env))
        boxes = changed(pictures[0], pictures[1]), changed(pictures[0], pictures[2])
        if 'blur' not in case and boxes != ((8, 16), (0, 0)) or boxes[1] != (0, 0):
            wrong.append(f'{case}: the cursor changes {boxes[0]} pixels of the screen, and {boxes[1]} stay')
        client('close', window)
    # Each window has its own count, so that a drawing one can be found.
    for window in 'xy':
        client('open', window)
    drawn()
    count = {key: w['commits'] for key, w in session.query('--perf')['windows'].items()}
    client('draw', 'y')
    now = {key: w['commits'] for key, w in session.query('--perf')['windows'].items()}
    x, y = sorted(count, key=int)
    if (now[x] - count[x], now[y] - count[y]) != (0, 1):
        wrong.append(f'one commit of y: {count}, then {now}')
    client.kill()
    assert not wrong, '\n'.join(wrong)
