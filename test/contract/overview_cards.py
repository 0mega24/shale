#!/usr/bin/env python3
"""A card of the Overview shows the whole window, also after the animation that hid it, and follows what its client draws
(shale-2cc.3). The chosen one has a ring around it with nothing over the content. Without a change shale draws nothing."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import pixel  # noqa: E402
from stage import Stage  # noqa: E402

RING, WIDTH, WHITE = (0, 0, 255), 4, (255, 255, 255)
CONFIG = f'''config{{["animation.profile"] = "default", ["overview.min_scale"] = 0.3,
    ["overview.selection_color"] = "#0000FFFF", ["overview.selection_width"] = {WIDTH}}}
workspace("one", {{"HEADLESS-1"}}) workspace("two", {{"HEADLESS-1"}})
'''
# The window (gtk: it draws in a subsurface), the backdrop (#000000FF covers the window), and the workspace that shows.
CASES = [(kind, dim, shown) for kind in ('', 'gtk') for dim, shown in (('#000000A0', 'one'), ('#000000FF', 'one'), ('#000000A0', 'two'))
         if not (kind and shown == 'two')]


def wrong(stage, blinks):
    """What is wrong in the picture of the card. blinks: the client shows its mark, white at 40,40, 8x16."""
    card, = stage.stream.cards.values()
    x, y, width, height = card['box'].values()
    frame = stage.capture()
    white = [(i, j) for j in range(height) for i in range(width) if pixel(frame, x + i, y + j) == WHITE]
    at = round(40 * width / 1280)
    if bool(white) != blinks or white and max(abs(n - at) for n in min(white)) > 1:
        return f'the mark is at {white[:1]} of the card, not {[at] * 2 * blinks}'
    middle = pixel(frame, x + width // 2, y + height // 2)
    if middle[2] > middle[0]:
        return f'the content has the color {middle}'
    ring = {pixel(frame, *place) for place in ((x + width // 2, y - 1), (x + width // 2, y + height), (x - WIDTH, y + height // 2),
                                               (x + width + WIDTH - 1, y + height // 2))}
    return '' if ring == {RING} else f'the ring has the colors {ring}'


with Stage(CONFIG, WLR_HEADLESS_OUTPUTS='1') as stage:
    client = stage.start('w')
    for case in CASES:
        kind, dim, shown = case
        stage.ipc('config', 'overview.dim_color', dim)
        stage.ipc('subspace', '-f', 'one')
        stage.do('w: open w gtk' if kind else 'w: open w; w: alpha w clear')
        stage.ipc('subspace', '-f', shown)
        stage.until(lambda: stage.windows()['w']['visible'] == (shown == 'one'), f'workspace {shown}')
        stage.ipc('overview', 'open')
        stage.wait(lambda: stage.stream.cards, 'the card')
        for blinks in True, False, True:
            stage.do('w: blink w; heard w frame w; forget')
            stage.until(lambda: not wrong(stage, blinks), lambda: f'{case}: {wrong(stage, blinks)}')
        stage.still()
        stage.ipc('overview', 'close')
        stage.do('w: close w')
        stage.until(lambda: not stage.windows(), 'the end of the window')
