#!/usr/bin/env python3
"""A card of the Overview shows the whole window, also after the animation that hid it, and the chosen one has a ring
around it with nothing over the content."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import capture, pixel  # noqa: E402
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

RING, WIDTH = (0, 0, 255), 4
WINDOW = (1280, 720)
CONFIG = f'''config{{border_width = 0, ["animation.profile"] = "default", ["overview.animation"] = "none", ["overview.dim_color"] = "#000000FF", ["overview.min_scale"] = 0.3,
    ["overview.selection_color"] = "#0000FFFF", ["overview.selection_width"] = {WIDTH}}}
workspace("one", {{"HEADLESS-1"}}) workspace("two", {{"HEADLESS-1"}})
'''


def main():
    with Session(CONFIG, WLR_HEADLESS_OUTPUTS='1') as session:
        client = session.client()
        client('open', 'web')
        client('alpha', 'web', 'clear')
        client('blink', 'web')  # white at 40,40, 8x16
        stream = Stream(session)
        stream.apply()
        session.watch(stream.socket, stream.catch_up)
        for shown in ('one', 'two'):
            session.ipc('subspace', '-f', shown)
            session.wait(lambda: session.query('--windows')[0]['visible'] == (shown == 'one'), f'workspace {shown}')
            session.ipc('overview', 'open')
            session.wait(lambda: stream.cards, 'the card')

            def wrong():
                box = next(iter(stream.cards.values()))['box']
                x, y, width, height = (box[key] for key in ('x', 'y', 'width', 'height'))
                frame = capture(session.env)
                white = [(i, j) for j in range(height) for i in range(width) if pixel(frame, x + i, y + j) == (255, 255, 255)]
                want = tuple(round(v * width / WINDOW[0]) for v in (40, 40))
                got = min(white, default=None)
                if got is None or max(abs(a - b) for a, b in zip(got, want)) > 1:
                    return f'the mark is at {got} of the card, not {want}'
                middle = pixel(frame, x + width // 2, y + height // 2)
                if middle[2] > middle[0]:
                    return f'the content has the color {middle}'
                ring = {pixel(frame, *at) for at in ((x + width // 2, y - 1), (x + width // 2, y + height), (x - WIDTH, y + height // 2),
                                                     (x + width + WIDTH - 1, y + height // 2))}
                return '' if ring == {RING} else f'the ring has the colors {ring}'
            session.wait(lambda: not wrong(), lambda: f'workspace {shown} is shown: {wrong()}')
            session.ipc('overview', 'close')


main()
