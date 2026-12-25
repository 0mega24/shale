#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The Overview in the event stream: each card, the selection, the filter and the search are what the picture shows.
A client sets the selection and the search. Shale keeps no record of it while nobody follows the stream."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Session  # noqa: E402
from stream import Stream  # noqa: E402

WIDTH, HEIGHT, EDGE = 2 * 1280, 720, 4
# On black no shadow is seen, and each window of the test client is grey.
CARD, SELECTED = b'\x80\x80\x80', b'\x5c\xc4\xc4'
CONFIG = r'''config{border_width = 0, ["overview.style"] = "windows", ["overview.animation"] = "none", ["overview.dim_color"] = "#000000FF", ["overview.selection_color"] = "#5CC4C4FF"}
animation("slow", {open = {tracks = {"opacity"}, duration_ms = 90, curve = "ease-out"}, close = {tracks = {"opacity"}, duration_ms = 10, curve = "ease-out"}, geometry = {tracks = {"scale"}, duration_ms = 70}})
workspace("one", {"HEADLESS-1"}) workspace("two", {"HEADLESS-1"}) workspace("three", {"HEADLESS-2"})
rule("hidden", {workspace = "two"})
bind("super+e", "\"$SHALEC_BIN\" overview toggle")
rule("Pineapple", {workspace = "three"})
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
    # Also without a window, and it stays when the last one closes.
    ('overview open', 'windows', 'all-workspaces', '', '', None),
    ('keys enter tab', 'windows', 'all-workspaces', '', '', None),
    ('client open early', 'windows', 'all-workspaces', '', 'early', 'early'),
    ('client close early', 'windows', 'all-workspaces', '', '', None),
    ('client open apple', 'windows', 'all-workspaces', '', 'apple', 'apple'),
    ('client open hidden', 'windows', 'all-workspaces', '', 'apple hidden', 'apple'),
    ('client open Pineapple', 'windows', 'all-workspaces', '', 'apple hidden Pineapple', 'apple'),
    ('client open pear', 'windows', 'all-workspaces', '', ALL, 'apple'),
    ('overview close', None, None, None, '', None),
    ('overview open', 'windows', 'all-workspaces', '', ALL, 'pear'),
    ('overview select {hidden}', 'windows', 'all-workspaces', '', ALL, 'hidden'),
    ('overview select {pear}', 'windows', 'all-workspaces', '', ALL, 'pear'),
    ('overview search APPLE', 'windows', 'all-workspaces', 'APPLE', 'apple Pineapple', 'apple'),
    ('overview select {Pineapple}', 'windows', 'all-workspaces', 'APPLE', 'apple Pineapple', 'Pineapple'),
    ('client title pear an_apple_too', 'windows', 'all-workspaces', 'APPLE', 'apple pear Pineapple', 'Pineapple'),
    ('client title pear -', 'windows', 'all-workspaces', 'APPLE', 'apple Pineapple', 'Pineapple'),
    ('client title pear Straße_ΌΣΟΣ_Ёж_İ', 'windows', 'all-workspaces', 'APPLE', 'apple Pineapple', 'Pineapple'),
    ('overview search STRAẞE_όσος_ёЖ_i', 'windows', 'all-workspaces', 'STRAẞE_όσος_ёЖ_i', 'pear', 'pear'),
    ('client title pear -', 'windows', 'all-workspaces', 'STRAẞE_όσος_ёЖ_i', '', None),
    ('overview search nothing', 'windows', 'all-workspaces', 'nothing', '', None),
    ('overview search ', 'windows', 'all-workspaces', '', ALL, 'apple'),
    ('client open late', 'windows', 'all-workspaces', '', f'{ALL} late', 'apple'),
    ('client close late', 'windows', 'all-workspaces', '', ALL, 'apple'),
    ('overview close', None, None, None, '', None),
    ('overview open --style switcher --filter current-workspace', 'switcher', 'current-workspace', '', 'apple pear', 'apple'),
    ('overview search ear', 'switcher', 'current-workspace', 'ear', 'pear', 'pear'),
    ('overview search ', 'switcher', 'current-workspace', '', 'apple pear', 'pear'),
    ('overview close', None, None, None, '', None),
    ('overview open', 'windows', 'all-workspaces', '', ALL, 'pear'),
    ('overview close', None, None, None, '', None),
    # The keys. A character goes to the search, and one with ctrl, alt or super does not.
    ('overview open', 'windows', 'all-workspaces', '', ALL, 'pear'),
    ('keys shift+a p', 'windows', 'all-workspaces', 'Ap', 'apple Pineapple', 'apple'),
    ('keys super+p ctrl+p alt+p super+h', 'windows', 'all-workspaces', 'Ap', 'apple Pineapple', 'apple'),
    ('keys p back', 'windows', 'all-workspaces', 'Ap', 'apple Pineapple', 'apple'),
    ('keys back back back', 'windows', 'all-workspaces', '', ALL, 'apple'),
    ('keys ö altgr+e', 'windows', 'all-workspaces', 'ö€', '', None),
    ('keys enter tab ctrl+l', 'windows', 'all-workspaces', 'ö€', '', None),  # nothing to take
    ('keys back', 'windows', 'all-workspaces', 'ö', '', None),
    ('keys ctrl+back', 'windows', 'all-workspaces', '', ALL, 'apple'),
    ('keys p space', 'windows', 'all-workspaces', 'p ', '', None),
    ('keys esc', 'windows', 'all-workspaces', '', ALL, 'apple'),  # first the text
    ('keys tab', 'windows', 'all-workspaces', '', ALL, 'pear'),
    ('keys shift+tab', 'windows', 'all-workspaces', '', ALL, 'apple'),
    ('keys ctrl+tab', 'windows', 'all-workspaces', '', ALL, 'pear'),  # no bind has it
    ('keys ctrl+shift+tab', 'windows', 'all-workspaces', '', ALL, 'apple'),
    ('keys super+tab', None, None, None, '', None),  # the bind that is there with each config
    ('keys super+tab', 'windows', 'all-workspaces', '', ALL, 'pear'),
    ('keys shift+tab', 'windows', 'all-workspaces', '', ALL, 'apple'),
    ('keys ctrl+l', 'windows', 'all-workspaces', '', ALL, 'pear'),
    ('keys ctrl+h', 'windows', 'all-workspaces', '', ALL, 'apple'),
    ('keys right', 'windows', 'all-workspaces', '', ALL, 'pear'),
    ('keys h', 'windows', 'all-workspaces', 'h', 'hidden', 'hidden'),
    (f'overview search {"x" * 254}', 'windows', 'all-workspaces', 'x' * 254, '', None),
    ('keys ö', 'windows', 'all-workspaces', 'x' * 254, '', None),  # no room for the whole character
    ('keys esc esc', None, None, None, '', None),
    # In the switch mode nothing types, and the letters move.
    ('overview open --style switcher --filter current-workspace', 'switcher', 'current-workspace', '', 'apple pear', 'apple'),
    ('overview search e', 'switcher', 'current-workspace', 'e', 'apple pear', 'apple'),
    ('keys p back ctrl+back', 'switcher', 'current-workspace', 'e', 'apple pear', 'apple'),
    ('overview search ', 'switcher', 'current-workspace', '', 'apple pear', 'apple'),
    ('keys shift+tab', 'switcher', 'current-workspace', '', 'apple pear', 'pear'),
    ('keys l', 'switcher', 'current-workspace', '', 'apple pear', 'apple'),
    ('keys super+tab', 'switcher', 'current-workspace', '', 'apple pear', 'pear'),  # not the bind: with a held key it goes on
    ('keys super+shift+tab', 'switcher', 'current-workspace', '', 'apple pear', 'apple'),
    ('keys h h', 'switcher', 'current-workspace', '', 'apple pear', 'pear'),
    ('keys l', 'switcher', 'current-workspace', '', 'apple pear', 'apple'),
    ('keys space', None, None, None, '', None),
    ('overview open --style switcher --filter current-workspace', 'switcher', 'current-workspace', '', 'apple pear', 'pear'),
    ('overview search nothing', 'switcher', 'current-workspace', 'nothing', '', None),
    ('keys super_l', None, None, None, '', None),  # its release ends the mode, also with nothing to take
    ('node {hidden} -g minimized=on', None, None, None, '', None),
    ('overview open', 'windows', 'all-workspaces', '', ALL, 'apple'),
    ('keys h i d enter', None, None, None, '', None),
]
CODES = {'a': 30, 'd': 32, 'e': 18, 'h': 35, 'i': 23, 'l': 38, 'p': 25, 'ö': 39, 'space': 57, 'back': 14, 'tab': 15,
         'enter': 28, 'esc': 1, 'right': 106, 'super_l': 125}
MODIFIERS = {'shift': 1, 'ctrl': 4, 'alt': 8, 'super': 64, 'altgr': 128}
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
    width, height, pixels = session.capture()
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
    overview = stream.overview or dict.fromkeys(('style', 'filter', 'search', 'selected'))
    return (overview['style'], overview['filter'], overview['search'],
            sorted(names[card['id']] for card in stream.cards.values()), names.get(overview['selected']))


def press(client, keys):
    for key in keys:
        *held, key = key.split('+')
        client('modifiers', str(sum(MODIFIERS[name] for name in held)))
        client('key', str(CODES[key]), '1')
        client('key', str(CODES[key]), '0')
        client('modifiers', '0')


def check_opening():
    """The picture is right in the end when the search changes while the Overview opens."""
    with Session(CONFIG.replace('["overview.animation"] = "none", ', ''), WLR_HEADLESS_OUTPUTS='2', KEY_LAYOUT='de') as session:
        client = session.client()
        client('modifiers', '0')
        for name in ('apple', 'hidden', 'Pineapple', 'pear'):
            client('open', name)
        stream = Stream(session)
        stream.apply()
        session.watch(stream.socket, stream.catch_up)
        for keys, cards in (('a p', 2), ('a p back back', 4)):
            stream.do('overview', 'open')
            press(client, keys.split())
            session.wait(lambda: len(stream.cards) == cards, lambda: f'{cards} cards, not {stream.cards}')
            check_picture(session, stream, f'{keys} while it opens')
            stream.do('overview', 'close')
            check_picture(session, stream, 'the close')


def main():
    check_opening()
    with Session(CONFIG, WLR_HEADLESS_OUTPUTS='2', KEY_LAYOUT='de') as session:
        client = session.client()
        client('modifiers', '0')  # the seat has a keyboard once there is a device
        stream = Stream(session)
        stream.apply()
        assert stream.overview is None and stream.cards == {}, (stream.overview, stream.cards)
        session.watch(stream.socket, stream.catch_up)

        places = {}
        for number, (step, *want) in enumerate(STEPS):
            ids = {window['app_id']: window['id'] for window in stream.windows.values()}
            program, *words = step.format(**ids).split(' ')
            want[3] = sorted(want[3].split())
            if program == 'client':
                client(*words)
            elif program == 'keys':
                press(client, words)
            elif number % 2:
                assert (done := stream.do(program, *words))['ok'], (step, done)
                assert says(stream) == tuple(want), f'{step}: {says(stream)}, not {want}, with the answer'
            else:
                session.ipc(program, *words)
            session.wait(lambda: says(stream) == tuple(want), lambda: f'{step}: {says(stream)}, not {want}')
            # A window draws at its new size, and the next frame moves the cards for that.
            client('sync')
            client('sync')
            session.capture()
            check_picture(session, stream, step)
            if stream.overview is None:
                places.clear()
                continue
            late = Stream(session)
            late.apply()
            session.watch(late.socket, late.catch_up)
            session.wait(lambda: (late.overview, late.cards) == (stream.overview, stream.cards),
                         lambda: f'{step}: {late.overview}, {late.cards}, not {stream.overview}, {stream.cards}')
            session.unwatch(late.socket)
            late.close()
            # The same windows have the same places, also after a search took some away.
            where = {id: card['box'] for id, card in stream.cards.items()}
            assert places.setdefault((*want[:2], *want[3]), where) == where, f'{step}: other places'

        # Enter took the window that the search found: it was hidden, on a workspace that was hidden too.
        session.wait(lambda: stream.focus['window'] == ids['hidden'], lambda: f'the focus {stream.focus}')
        assert stream.windows[str(ids['hidden'])]['flags'] == [], stream.windows
        session.ipc('node', str(ids['pear']), '-f')

        # A key that the Overview does not use goes to the binds with super: the one that opened it closes it.
        client('modifiers', '64')
        for opened in (True, False):
            client('key', str(CODES['e']), '1')
            session.wait(lambda: (stream.overview is not None) == opened, f'super+e, open: {opened}')
            check_picture(session, stream, f'super+e, open: {opened}')
            client('key', str(CODES['e']), '0')
        client('modifiers', '0')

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
            assert (stream.overview or {'card_move_ms': None})['card_move_ms'] == want, (step, want, stream.overview)
        session.ipc('config', 'overview.animation', 'none')
        assert stream.do('overview', 'search', 'pear')['ok'] and stream.overview['card_move_ms'] == 0, stream.overview
        stream.do('overview', 'close')
        check_picture(session, stream, 'the close after the moves')

        # Without a client no record changes.
        session.unwatch(stream.socket)
        stream.close()
        session.leave_stream()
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
            session.ipc('query', '-T')
        assert (session.path/'told').read_text() == f'{ids["pear"]} 4', (session.path/'told').read_text()

        # The first client that comes has them in its full state.
        first = Stream(session)
        first.apply()
        assert first.overview['selected'] == ids['pear'] and len(first.cards) == 4, (first.overview, first.cards)


main()
