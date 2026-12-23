#!/usr/bin/env python3
"""The Overview in the event stream: each card, the selection, the filter and the search are what the picture shows.
A client sets the selection and the search. Shale keeps no record of it while nobody follows the stream."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent.parent/'support'))
from desktop_session import capture  # noqa: E402
from session import HANG, Failed, Session  # noqa: E402
from stream import Stream  # noqa: E402

WIDTH, HEIGHT, EDGE = 2 * 1280, 720, 4
# On black no shadow is seen, and each window of the test client is grey.
CARD, SELECTED = b'\x80\x80\x80', b'\x5c\xc4\xc4'
CONFIG = '''config{["overview.animation"] = "none", ["overview.dim_color"] = "#000000FF", ["overview.selection_color"] = "#5CC4C4FF"}
monitor("unknown:unknown:HEADLESS-1", {desktop = {"one", "two"}})
monitor("unknown:unknown:HEADLESS-2", {desktop = {"three"}})
rule("hidden", {desktop = "two"})
rule("Pineapple", {desktop = "three"})
'''
ALL = 'apple pear hidden Pineapple'
# A step for shale or for the client, then the mode, the filter, the search, the cards and the selected window.
STEPS = [
    ('overview open', 'expose', 'all-desktops', '', ALL, 'pear'),
    ('overview select {hidden}', 'expose', 'all-desktops', '', ALL, 'hidden'),
    ('overview select {pear}', 'expose', 'all-desktops', '', ALL, 'pear'),
    ('overview search APPLE', 'expose', 'all-desktops', 'APPLE', 'apple Pineapple', 'apple'),
    ('overview select {Pineapple}', 'expose', 'all-desktops', 'APPLE', 'apple Pineapple', 'Pineapple'),
    ('client title pear an_apple_too', 'expose', 'all-desktops', 'APPLE', 'apple pear Pineapple', 'Pineapple'),
    ('client title pear -', 'expose', 'all-desktops', 'APPLE', 'apple Pineapple', 'Pineapple'),
    ('overview search nothing', 'expose', 'all-desktops', 'nothing', '', None),
    ('overview search ', 'expose', 'all-desktops', '', ALL, 'apple'),
    ('client open late', 'expose', 'all-desktops', '', f'{ALL} late', 'apple'),
    ('client close late', 'expose', 'all-desktops', '', ALL, 'apple'),
    ('overview close', None, None, None, '', None),
    ('overview open --mode switch --filter current-desktop', 'switch', 'current-desktop', '', 'apple pear Pineapple', 'Pineapple'),
    ('overview search ear', 'switch', 'current-desktop', 'ear', 'pear', 'pear'),
    ('overview close', None, None, None, '', None),
    ('overview open', 'expose', 'all-desktops', '', ALL, 'pear'),
    ('overview close', None, None, None, '', None),
]
REFUSED = [
    ('', 'overview select {pear}', 'the overview is not open'),
    ('', 'overview search pear', 'the overview is not open'),
    ('overview open', 'overview select 9999', 'no card for this window'),
    ('overview search apple', 'overview select {pear}', 'no card for this window'),
]


def paint(picture, box, color):
    x, y, width, height = box
    for row in range(y, y + height):
        start = (row * WIDTH + x) * 3
        picture[start:start + width * 3] = color * width


def differs(session, stream):
    """The first pixel that is not as the stream says, or None. The round corners of the selection are left out."""
    width, height, pixels = capture(session.env)
    assert (width, height) == (WIDTH, HEIGHT), (width, height)
    want, got, corners = bytearray(len(pixels)), bytearray(pixels), []
    boxes = {id: tuple(card['box'][key] for key in ('x', 'y', 'width', 'height')) for id, card in stream.cards.items()}
    if stream.overview['selected']:
        x, y, width, height = boxes[str(stream.overview['selected'])]
        paint(want, (x - EDGE, y - EDGE, width + 2 * EDGE, height + 2 * EDGE), SELECTED)
        corners = [(cx, cy, EDGE, EDGE) for cx in (x - EDGE, x + width) for cy in (y - EDGE, y + height)]
    for box in boxes.values():
        paint(want, box, CARD)
    for corner in corners:
        paint(want, corner, b'\0\0\0')
        paint(got, corner, b'\0\0\0')
    if want == got:
        return None
    if __import__('os').environ.get('DUMP'):
        rows=[(r, [ (m.start()//3, (m.end())//3) for m in __import__('re').finditer(rb'(?:\x80\x80\x80)+', bytes(got[r*WIDTH*3:(r+1)*WIDTH*3]))]) for r in range(HEIGHT)]
        last=None
        for r,x in rows:
            if x!=last: print(r,x)
            last=x
        print(boxes, stream.overview); sys.exit(1)
    at = next(i for i in range(len(want)) if want[i] != got[i]) // 3
    return at % WIDTH, at // WIDTH, got[at * 3:at * 3 + 3].hex(), want[at * 3:at * 3 + 3].hex()


def check_picture(session, stream, step):
    """A frame follows a command, and nothing tells when it is there."""
    end = time.monotonic() + HANG
    while (wrong := differs(session, stream)) is not None:
        assert time.monotonic() < end, f'{step}: at {wrong[:2]} the picture has {wrong[2]} and the stream {wrong[3]}'


def says(stream):
    names = {window['id']: window['app_id'] for window in stream.windows.values()}
    overview = stream.overview or dict.fromkeys(('mode', 'filter', 'search', 'selected'))
    return (overview['mode'], overview['filter'], overview['search'],
            sorted(names[card['id']] for card in stream.cards.values()), names.get(overview['selected']))


def main():
    with Session(CONFIG, WLR_HEADLESS_OUTPUTS='2') as session:
        client = session.client()
        for name in ('apple', 'hidden', 'Pineapple', 'pear'):
            client('open', name)
        stream = Stream(session)
        stream.apply()
        ids = {window['app_id']: window['id'] for window in stream.windows.values()}
        assert stream.overview is None and stream.cards == {}, (stream.overview, stream.cards)
        session.watch(stream.socket, stream.catch_up)

        places = {}
        for number, (step, *want) in enumerate(STEPS):
            program, *words = step.format(**ids).split(' ')
            want[3] = sorted(want[3].split())
            if program == 'client':
                client(*words)
            elif number % 2:  # a number is the window here, and its node on the other socket
                assert (done := stream.do(program, *words))['ok'], (step, done)
                assert says(stream) == tuple(want), f'{step}: {says(stream)}, not {want}, with the answer'
            else:
                nodes = {str(window['id']): str(window['node']) for window in stream.windows.values()}
                session.ipc(program, *(nodes.get(word, word) for word in words))
            session.wait(lambda: says(stream) == tuple(want), lambda: f'{step}: {says(stream)}, not {want}')
            if stream.overview is None:
                continue
            check_picture(session, stream, step)
            # The same windows have the same places, also after a search took some away.
            where = {id: card['box'] for id, card in stream.cards.items()}
            assert places.setdefault((*want[:2], *want[3]), where) == where, f'{step}: other places'
            late = Stream(session)
            late.apply()
            assert (late.overview, late.cards) == (stream.overview, stream.cards), f'{step}: {late.overview}, {late.cards}'
            late.close()

        for before, step, reason in REFUSED:
            if before:
                assert stream.do(*before.split())['ok']
            done = stream.do(*step.format(**ids).split())
            assert not done['ok'] and reason in done['error'], (step, done)
        stream.do('overview', 'close')

        # Without a client no record changes.
        session.unwatch(stream.socket)
        stream.close()
        for step in ('open', 'select focused', 'search apple', 'close'):
            session.ipc('overview', *step.split())
        after = Stream(session)
        after.apply()
        assert after.revision == stream.revision, (after.revision, stream.revision)
        try:
            session.ipc('overview', 'select', 'focused')
            raise AssertionError('a select without an overview')
        except Failed:
            pass


main()
