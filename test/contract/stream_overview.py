#!/usr/bin/env python3
"""The Overview in the event stream: each card, the selection, the filter and the search are what the picture shows.
A client sets the selection and the search. Shale keeps no record of it while nobody follows the stream."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent.parent/'support'))
from desktop_session import capture  # noqa: E402
from session import HANG, Session  # noqa: E402
from stream import Stream  # noqa: E402

WIDTH, HEIGHT, EDGE = 2 * 1280, 720, 4
# On black no shadow is seen, and each window of the test client is grey.
CARD, SELECTED = b'\x80\x80\x80', b'\x5c\xc4\xc4'
CONFIG = '''config{["overview.animation"] = "none", ["overview.dim_color"] = "#000000FF", ["overview.selection_color"] = "#5CC4C4FF"}
profile("slow", {open = {tracks = {"opacity"}, duration_ms = 90, curve = "ease-out"}, close = {tracks = {"opacity"}, duration_ms = 10, curve = "ease-out"}, geometry = {tracks = {"scale"}, duration_ms = 70}})
monitor("unknown:unknown:HEADLESS-1", {desktop = {"one", "two"}})
monitor("unknown:unknown:HEADLESS-2", {desktop = {"three"}})
rule("hidden", {desktop = "two"})
rule("Pineapple", {desktop = "three"})
on("window", function(new)
    if new.title == "tell" then
        local cards = 0
        for _ in pairs(shale.get("card")) do cards = cards + 1 end
        local file = io.open(os.getenv("XDG_RUNTIME_DIR") .. "/told", "w")
        file:write(shale.get("overview").selected, " ", cards)
        file:close()
    end
end)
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
    ('overview search ', 'switch', 'current-desktop', '', 'apple pear Pineapple', 'pear'),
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
    if stream.overview is None:  # the first window is there again, and not the dark behind the cards
        shown = pixels[(100 * WIDTH + 100) * 3:][:3]
        return None if shown == CARD else (100, 100, shown.hex(), CARD.hex())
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
    at = next(i for i in range(len(want)) if want[i] != got[i]) // 3
    return at % WIDTH, at // WIDTH, got[at * 3:at * 3 + 3].hex(), want[at * 3:at * 3 + 3].hex()


def check_picture(session, stream, step):
    """A frame follows a command, and nothing tells when it is there."""
    end = time.monotonic() + HANG
    while (wrong := differs(session, stream)) is not None:
        session.poll()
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
            check_picture(session, stream, step)
            if stream.overview is None:
                places.clear()
                continue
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
        check_picture(session, stream, 'the last close')

        # How long a card takes to a new box: of the profile for the open, and of its geometry after that.
        session.ipc('config', 'overview.animation', 'slow')
        for step, want in (('open', 90), ('search apple', 70), ('close', None), ('open', 90)):
            assert stream.do('overview', *step.split())['ok']
            assert (stream.overview or {'move': None})['move'] == want, (step, want, stream.overview)
        session.ipc('config', 'overview.animation', 'none')
        assert stream.do('overview', 'search', 'pear')['ok'] and stream.overview['move'] == 0, stream.overview
        stream.do('overview', 'close')
        check_picture(session, stream, 'the close after the moves')

        # Without a client no record changes.
        session.unwatch(stream.socket)
        stream.close()
        for step in ('open', 'select focused', 'search apple', 'close'):
            session.ipc('overview', *step.split())
        after = Stream(session)
        after.apply()
        assert after.revision == stream.revision, (after.revision, stream.revision)
        after.close()

        # Lua gets them all the same.
        session.ipc('overview', 'open')
        session.ipc('overview', 'search', '')  # the close can still run, and then the old search is there
        session.ipc('overview', 'select', 'focused')
        client('title', 'pear', 'tell')
        for _ in range(2):  # the second one comes after the end of the turn
            session.ipc('query', '-M')
        assert (session.path/'told').read_text() == f'{ids["pear"]} 4', (session.path/'told').read_text()

        # The first client that comes has them in its full state.
        first = Stream(session)
        first.apply()
        assert first.overview['selected'] == ids['pear'] and len(first.cards) == 4, (first.overview, first.cards)


main()
