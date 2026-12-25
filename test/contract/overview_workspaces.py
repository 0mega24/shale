#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The Overview beside the table of overview_table.py: the bar above it, the free workspace, the search, the look of a card,
the settings of an open one, and the moves at the start and the end."""
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import pixel  # noqa: E402
from overview_stage import GREY, OverviewStage  # noqa: E402
from stage import FAKES, MIDDLE  # noqa: E402

BAR = 60
SLOW = '''animation("slow", {open = {tracks = {"opacity"}, duration_ms = 1200, curve = "linear"},
    close = {tracks = {"opacity"}, duration_ms = 1200, curve = "linear"}, geometry = {tracks = {"scale"}, duration_ms = 1200}})
'''


def bar():
    """A bar that maps before or during the Overview is above it, and works. The windows get nothing."""
    with OverviewStage() as stage:
        client = stage.start('bar', 'pointer')
        stage.move(640, 700)
        client('layer', 'bar', 'top', str(BAR), 'demand')
        stage.overview()
        stage.until(lambda: stage.look('HEADLESS-1', 0, 0, 1280, BAR) == GREY, 'the bar above the Overview')
        client('layer', 'late', 'overlay', str(BAR))
        stage.until(lambda: stage.look('HEADLESS-1', 0, 0, 1280, 2 * BAR) == GREY, 'a second bar that maps now')
        # The panels leave its place free, and the line of names too.
        assert all(label['y'] >= BAR for label in stage.thumbnails('label').values()), stage.thumbnails('label')
        stage.forget()
        stage.move(600, 10)
        stage.press()
        stage.release()
        stage.wait(lambda: any(e.startswith('press') for e in client.events), lambda: f'the press on the bar: {client.events}')
        assert stage.stream.overview, 'the click on the bar closed the Overview'
        stage.to_middle(stage.cards()['w3'])
        stage.wait(lambda: any(e.startswith('leave') for e in client.events), lambda: f'the pointer to leave the bar: {client.events}')
        assert stage.selected() == 'w3'
        # What takes all keys gets them: a launcher.
        client('layer', 'bar', 'top', str(BAR), 'exclusive')
        stage.settle()
        stage.key(30)
        stage.settle()
        assert stage.stream.overview['search'] == '', stage.stream.overview
        client('layer', 'bar', 'top', str(BAR), 'none')
        stage.settle()
        stage.key(30)
        stage.wait(lambda: stage.stream.overview['search'] == 'a', 'the keys go to the Overview again')
        # A window over the whole monitor covers the bar, and after the Overview it does again.
        stage.overview('close')
        client('close', 'late')
        stage.node('w3', '-t', 'fullscreen')
        stage.named['w3']('blink', 'w3')

        def mark():
            return stage.look('HEADLESS-1', 42, 44, 4, 8)
        stage.until(lambda: mark() == 'ffffff', 'the window over the bar')
        stage.overview()
        stage.until(lambda: mark() == GREY, 'the bar above the Overview again')
        stage.overview('close')
        stage.until(lambda: mark() == 'ffffff', 'the window over the bar again')


def clicks():
    """A panel beside a window is its workspace, and beside the panels the Overview ends."""
    with OverviewStage(empty_workspaces=True) as stage:
        stage.overview()
        # a3 is empty and beside a2: half of it is in the picture.
        stage.click(stage.thumbnails()['a3'], dx=-200)
        stage.wait(lambda: stage.shown() == ['a3'] and not stage.stream.overview, lambda: f'a3, not {stage.shown()}')
        stage.overview()
        stage.wait(lambda: 'a4' in stage.thumbnails(), 'the panels')
        stage.move(640, 4)
        stage.press()
        stage.release()
        stage.wait(lambda: not stage.stream.overview, 'a click beside the panels to end it')
        assert stage.shown() == ['a3']
        # A small movement is a click, and a middle click closes the window.
        stage.ipc('subspace', '-f', 'a2')
        stage.overview()
        stage.to_middle(stage.cards()['w3'])
        stage.press()
        stage.to_middle(stage.cards()['w3'], 3, 3)
        stage.release()
        stage.wait(lambda: not stage.stream.overview, 'a click with a small movement')
        stage.overview()
        stage.to_middle(stage.cards()['w3'])
        stage.press(MIDDLE)
        stage.release(MIDDLE)
        stage.wait(lambda: 'w3' not in stage.windows(), 'the middle click to close w3')
        # A drag that ends beside the panels moves nothing.
        stage.ipc('overview', 'select', stage.windows()['w4']['id'])
        stage.settle()
        before = stage.cards()
        stage.to_middle(before['w4'])
        stage.press()
        stage.move(640, 4)
        stage.release()
        stage.settle()
        assert stage.home('w4') == 'a4' and stage.stream.overview and stage.cards() == before, stage.cards()
        # A finger does the same as the pointer, and one that shale takes away leaves the card where it was.
        for end, home in (('cancel', 'a4'), ('up', 'a3')) if FAKES else ():
            stage.look('HEADLESS-1', 0, 0, 1, 1)  # as in to_middle: the next finger finds the card where it is drawn
            stage.fake('panel HEADLESS-1')
            for step in 'down', 'motion':
                box = stage.cards()['w4'] if step == 'down' else stage.thumbnails()['a3']
                stage.fake('touch', step, 7, (box['x'] + box['width'] / 2) / 1280, (box['y'] + box['height'] / 2) / 720)
            stage.fake('touch', end, 7)
            stage.until(lambda home=home: stage.home('w4') == home and stage.stream.overview, lambda: f'{end}: w4 is on {stage.home("w4")}')


def search():
    """What the search does not find stays in its place, dark, and no key chooses it."""
    with OverviewStage() as stage:
        stage.overview()
        stage.wait(lambda: len(stage.cards()) == 4, 'the cards')
        places = stage.cards()
        stage.overview('search', 'w3')
        names = stage.names()
        stage.wait(lambda: [names[i] for i, c in stage.stream.cards.items() if c['found']] == ['w3'], lambda: stage.stream.cards)
        assert stage.cards() == places
        box = places['w4']
        assert stage.selected() == 'w3'
        stage.press_key('tab')
        assert stage.selected() == 'w3'
        stage.overview('search', 'w')
        stage.overview('search', 'w4')
        stage.wait(lambda: stage.selected() == 'w4', 'the choice goes to w4')
        box = stage.cards()['w3']
        assert box != places['w3'], 'the workspace of w4 did not come to the middle'
        x = max(box['x'], 8) + 60
        dark = stage.look('HEADLESS-1', x, box['y'] + 60, 20, 20)
        assert dark not in ('mixed', GREY), dark
        stage.overview('search', 'nothing')
        stage.wait(lambda: stage.stream.overview['selected'] is None, 'no choice')
        stage.press_key('enter')
        assert stage.stream.overview
        stage.press_key('esc')
        stage.wait(lambda: stage.stream.overview['search'] == '' and all(c['found'] for c in stage.stream.cards.values()), 'the end of the search')


def dark():
    """What the search does not find is darker than what it finds: it hides the wallpaper as before."""
    with OverviewStage(empty_workspaces=True) as stage:
        wall = stage.start('wall')
        wall('layer', 'wall', 'background', '720')
        wall('blink', 'wall')  # white at 40,40, 8x16
        stage.overview()
        box, free = stage.cards()['w3'], stage.thumbnails()['a3']

        def mark(at):
            return stage.look('HEADLESS-1', at['x'] + 22, at['y'] + 22, 1, 4)
        stage.until(lambda: mark(free) == 'ffffff', 'the mark of the wallpaper on an empty panel')
        stage.overview('search', 'w4')
        stage.overview('search', 'w3')
        stage.until(lambda: stage.look('HEADLESS-1', box['x'] + 60, box['y'] + 60, 9, 9) == GREY, 'the window that it finds')
        stage.overview('search', 'nothing')
        stage.settle()
        there = stage.look('HEADLESS-1', box['x'] + 60, box['y'] + 60, 9, 9)
        assert mark(box) == there and int(there[:2], 16) < 0x60, f'a window that it does not find: {mark(box)} over the mark, {there} beside'


def rows():
    """In the rows only the wallpaper is behind the cards, and a window that is shown flies to its place without a fade."""
    slow = 'animation("slow", {open = {duration_ms = 0}, close = {duration_ms = 700, curve = "linear"}, geometry = {duration_ms = 0}})\n'
    with OverviewStage(config=slow, style='windows', animation='slow', dim_color='#00000080', select_on_hover=False) as stage:
        stage.move(640, 719)
        stage.overview()
        stage.wait(lambda: len(stage.cards()) == 4, 'the cards')
        bottom = max(box['y'] + box['height'] for box in stage.cards().values())
        assert bottom < 700, stage.cards()
        behind = stage.look('HEADLESS-1', 10, bottom + 8, 600, 4)
        assert behind == '000000', f'the window of the workspace is behind the cards: {behind}'
        box = stage.cards()['w3']
        assert stage.selected() == 'w3'
        stage.ipc('overview', 'close')
        seen = set()
        x, y = box['x'] + box['width'] // 2, box['y'] + box['height'] // 2
        while stage.stream.overview:
            seen.add(stage.look('HEADLESS-1', x, y, 4, 4))
        assert seen <= {GREY}, f'the window on its way back has the colors {seen}'


def cursor():
    """The Overview has its own pointer from the start, also where a window has hidden it."""
    with OverviewStage() as stage:
        def place():
            return stage.look('HEADLESS-1', 780, 340, 40, 40)
        stage.fake('mouse', 'plug')
        stage.node('w3', '-g', 'minimized')
        stage.move(800, 360)
        stage.start('top', 'pointer')('no-cursor')
        stage.named['top']('open', 'top')
        stage.until(lambda: place() == GREY, 'the window to hide the pointer')
        stage.overview()
        stage.until(lambda: place() == 'mixed', 'the pointer of the Overview')


def swap():
    """A private window stays black in a picture when it changes its place in the open Overview."""
    with OverviewStage(config='rule("private", {private = "black"})\n') as stage:
        stage.x11_display()
        stage.node('w3', '-g', 'minimized')
        stage.open('private', program='X11_TEST_CLIENT_BIN')  # white, and the other one is grey
        stage.open('other')
        stage.overview()

        def middles():
            return {name: stage.look('HEADLESS-1', box['x'] + box['width'] // 2, box['y'] + box['height'] // 2, 20, 20)
                    for name, box in stage.cards().items() if name in ('private', 'other')}
        want = {'private': '000000', 'other': GREY}
        stage.until(lambda: middles() == want, middles)
        places = stage.cards()
        stage.node('private', '-s', stage.windows()['other']['id'])
        for _ in range(3):
            stage.named['other']('draw', 'other')
            stage.settle()
            assert 'ffffff' not in middles().values(), middles()
        stage.until(lambda: stage.cards()['private']['x'] == places['other']['x'] and middles() == want, middles)


def bigger():
    """The dark behind the cards covers a monitor that grows while the Overview is open."""
    for style in ('workspaces', 'windows'):
        with OverviewStage(style=style) as stage:
            stage.start('wall')('layer', 'wall', 'background', '0')
            stage.overview()
            stage.ipc('monitor', 'HEADLESS-1', '--mode', '1920x1080')
            stage.until(lambda: stage.look('HEADLESS-1', 1900, 1060, 8, 8) == '000000', f'the dark in the new corner, {style}')
            assert stage.stream.overview


def glass():
    """A bar of glass that takes the cheap picture of the wallpaper when it can shows the dark Overview behind it."""
    config = 'config{["blur.enabled"] = true, ["blur.noise"] = 0}\nrule("glass", {blur = true, blur_xray = "auto", blur_ignore_transparent = true})\n'
    with OverviewStage(config=config) as stage:
        stage.start('wall')('layer', 'wall', 'background', '0')
        stage.start('glass')('layer', 'glass', 'top', '141', 'bar')
        stage.node('w3', '-g', 'minimized')  # below the glass is the wallpaper alone

        def color():
            return int(stage.look('HEADLESS-1', 640, 46, 8, 1)[:2], 16)
        stage.settle()
        before = color()
        stage.overview()
        stage.until(lambda: color() < before - 0x20, lambda: f'the glass to be darker than {before:x}, not {color():x}')


def look():
    """A card has the border of the window at its scale, and windows that cover each other lie side by side."""
    config = 'config{border_width = 8, unfocused_border_color = "#00FF00", focused_border_color = "#00FF00", ["overview.selection_width"] = 4}\n'
    with OverviewStage(config=config, selection_color='#FF0000FF') as stage:
        stage.overview()
        stage.wait(lambda: 'w3' in stage.cards(), 'the cards')
        box = stage.cards()['w3']
        y = box['y'] + box['height'] // 2

        def line():
            frame = stage.capture('HEADLESS-1')
            return [pixel(frame, box['x'] - i, y) for i in range(9, 0, -1)]
        want = [(255, 0, 0)] * 4 + [(0, 255, 0)] * 4
        stage.until(lambda: line()[1:] == want, lambda: f'the mark and the border at half size: {line()}')
        stage.overview('close')
        stage.ipc('subspace', 'a1', '-l', 'monocle')
        stage.overview()
        stage.wait(lambda: 'w1' in stage.cards(), 'the cards')
        a, b, panel = stage.cards()['w1'], stage.cards()['w2'], stage.thumbnails()['a1']
        assert a['x'] + a['width'] <= b['x'] or b['x'] + b['width'] <= a['x'] or a['y'] + a['height'] <= b['y'], (a, b)
        for card in (a, b):
            assert card['x'] >= panel['x'] and card['x'] + card['width'] <= panel['x'] + panel['width'], (card, panel)


CHANGES = ('node w3 -w a1', 'node w4 -t floating', 'node w4 -w a2', 'node w4 -v 90 60', 'node w4 -t fullscreen', 'node w4 -w a5', 'node w4 -t tiled',
           'node w2 -m HEADLESS-2', 'node w2 -s w5', 'subspace a1 -s a5', 'subspace a1 -l monocle', 'subspace a1 -l tree', 'subspace -f a4', 'node w3 -g minimized',
           'monitor HEADLESS-1 --scale 0.75 --transform 90', 'monitor HEADLESS-1 --scale 1 --transform normal', 'monitor HEADLESS-1 --position 0,300',
           'monitor HEADLESS-2 --scale 1.5', 'monitor HEADLESS-2 --enabled false', 'monitor HEADLESS-2 --enabled true')


def changes():
    """What changes a window, a subspace or a monitor from outside shows in the open Overview: a new build of it has the same places."""
    with OverviewStage(2) as stage:
        def places():
            stage.look('HEADLESS-1', 0, 0, 1, 1)  # with the next frame
            stage.settle()
            return stage.thumbnails(), stage.cards()
        stage.overview()
        wrong = []
        for change in CHANGES:
            stage.ipc(*(str(stage.windows()[word]['id']) if word in stage.windows() else word for word in change.split()))
            shown = places()
            stage.ipc('config', 'border_width', '0')  # each setting builds it again
            wrong += [change] if shown != places() else []
        assert not wrong, f'the Overview is as before: {wrong}'


def corners():
    """The wallpaper of a panel has round corners at each scale, also where its height is no round number of pixels."""
    with OverviewStage(shown='a3') as stage:
        stage.ipc('monitor', 'HEADLESS-1', '--mode', '720x1280')
        stage.start('wall')('layer', 'wall', 'background', '1280')
        for scale in ('0.3008', '0.35', '0.5'):
            stage.ipc('config', 'overview.min_scale', scale)
            stage.overview()
            box = stage.thumbnails()['a3']
            right, bottom = box['x'] + box['width'] - 2, box['y'] + box['height'] - 2
            stage.until(lambda: stage.look('HEADLESS-1', box['x'] + 30, bottom, 2, 2) == GREY, f'the wallpaper at {scale}')
            for x in (box['x'], right):
                for y in (box['y'], bottom):
                    assert stage.look('HEADLESS-1', x, y, 2, 2) == '000000', f'the corner {x} {y} of {box} at {scale}'
            stage.overview('close')


def settings():
    """An open Overview takes each setting at once."""
    with OverviewStage() as stage:
        stage.overview()
        stage.wait(lambda: list(stage.thumbnails()) == ['a1', 'a2', 'a4', 'a5'], lambda: stage.thumbnails())
        for name, value, want in (('empty_workspaces', 'true', lambda p, c: len(p) == 5),
                                  ('direction', 'vertical', lambda p, c: p['a1']['x'] == p['a2']['x'] and p['a1']['y'] < p['a2']['y']),
                                  ('min_scale', '0.3', lambda p, c: p['a1']['width'] == 384),
                                  ('style', 'windows', lambda p, c: not p and len(c) == 4),
                                  ('style', 'workspaces', lambda p, c: len(p) == 5),
                                  ('direction', 'horizontal', lambda p, c: p['a1']['y'] == p['a2']['y'])):
            stage.ipc('config', f'overview.{name}', value)
            stage.wait(lambda: want(stage.thumbnails(), stage.cards()), lambda: f'{name} {value}: {stage.thumbnails()}')
        stage.overview('close')
        for mode, panels in (('windows', 0), ('workspaces', 5), ('switcher', 0)):
            stage.overview('open', '--style', mode)
            stage.wait(lambda: len(stage.thumbnails()) == panels and stage.cards(), lambda: f'--style {mode}: {stage.thumbnails()}')
            assert stage.stream.overview['style'] == mode
            stage.overview('close')


def moves():
    """The first picture of the Overview and the last one are the desktop, and a window flies to its place in one move."""
    with OverviewStage(config=SLOW, animation='slow', style='windows') as stage:
        def boxes():
            """The columns and the brightness of the brightest pixels in the middle row of the monitor."""
            width, _, data = stage.capture('HEADLESS-1')
            row = data[360 * width * 3:361 * width * 3:3]
            full = [x for x in range(width) if row[x] == 0x80]
            return (full[-1] - full[0], max(row)) if full else (0, max(row))

        def flies():
            """It takes the window of a4. False: the machine was busy, and the first picture is too late to show the flight."""
            stage.ipc('subspace', '-f', 'a2')
            stage.overview()
            time.sleep(1.4)  # the end of the open has no sign
            stage.ipc('overview', 'select', stage.windows()['w4']['id'])
            stage.settle()
            home = stage.windows()['w4']['box']
            stage.key(28)
            end, seen = time.monotonic() + 1.0, []
            while time.monotonic() < end or len(seen) < 2:  # a busy machine takes one in that time
                seen.append(boxes()[0])
            assert stage.focused() == 'w4' and stage.shown() == ['a4'], 'the choice waits for the end of the animation'
            assert seen == sorted(seen), f'the widths of the card that flies: {seen}'
            stage.until(lambda: boxes()[0] >= home['width'] - 2, lambda: f'the window: {boxes()}')
            return seen[0] < home['width'] * .8 and seen[0] < seen[-1]
        stage.ipc('config', 'overview.selection_width', '1')
        stage.until(flies, 'a picture of the card on its way')


def glide():
    """A new place for the cards starts a move also when a step of shale takes longer than a ms."""
    slow = 'animation("slow", {open = {duration_ms = 0}, geometry = {duration_ms = 600000}})\n'
    with OverviewStage(config=slow, animation='slow', style='windows') as stage:
        stage.overview()
        before, places = stage.capture('HEADLESS-1'), stage.cards()
        stage.fake('clock', 0, 1)
        stage.ipc('config', 'overview.outer_gap', '200')
        stage.wait(lambda: stage.cards() != places, 'the new places')
        for _ in range(3):
            pixels = stage.capture('HEADLESS-1')[2]
            far = sum(abs(a - b) > 40 for a, b in zip(pixels[::97], before[2][::97])) / len(pixels[::97])
            assert far < .02, f'{far:.0%} of the picture is at its new place at once'


def zoom():
    # So slow that the load of the machine does not matter for the first picture.
    with OverviewStage(config=SLOW.replace('1200', '600000') + 'config("border_width", 6)\n', animation='slow') as stage:
        def desktop():
            return stage.capture('HEADLESS-1')[2]
        before = desktop()
        stage.ipc('overview', 'open')
        first = desktop()
        far = sum(abs(a - b) > 40 for a, b in zip(first[::97], before[::97])) / len(before[::97])
        assert far < .02, f'{far:.0%} of the first picture is not the desktop'
        stage.ipc('config', 'overview.animation', 'none')
        stage.ipc('overview', 'close')
        stage.until(lambda: desktop() == before, 'the desktop as it was')


def again():
    """An open that comes while the Overview closes is a new one: no search, no old choice, no old places, and the switch row stays."""
    slow = 'animation("slow", {open = {duration_ms = 0}, close = {duration_ms = 3000, curve = "linear"}, geometry = {duration_ms = 600000}})\n'
    with OverviewStage(config=slow, style='windows', animation='slow') as stage:
        stage.overview()
        new = stage.selected(), stage.cards()
        stage.overview('search', 'w4')
        stage.press_key('enter')
        assert stage.stream.overview is None and stage.shown() == ['a4'], 'Enter takes the window'
        stage.overview()
        assert stage.stream.overview['search'] == '' and len(stage.cards()) == 4, stage.stream.overview
        stage.node('w4', '-g', 'minimized')
        stage.settle()
        box = stage.cards()['w4']
        stage.press_key('esc')

        def light():
            return int(stage.look('HEADLESS-1', box['x'] + 60, box['y'] + 60, 9, 9)[:2], 16)
        stage.until(lambda: 0 < light() < 0x60, lambda: f'the window that was the last choice to fade as the others: {light():x}')
        stage.ipc('subspace', '-f', 'a2')
        stage.overview()
        found = stage.selected(), stage.cards()
        assert found == new, f'the focus changed in the fade: {new}, not {found}'
    with OverviewStage(config=slow, animation='slow', style='switcher') as stage:
        stage.overview()
        stage.press_key('enter')
        assert stage.stream.overview is None
        stage.overview()
        assert stage.stream.overview, 'the second switch row closes at once'


def other():
    """An open with other options that comes while the Overview closes gives what they say, and not the old one again."""
    slow = 'animation("slow", {open = {duration_ms = 0}, close = {duration_ms = 600000}, geometry = {duration_ms = 0}})\n'
    with OverviewStage(config=slow, animation='slow') as stage:
        def says():
            stage.settle()
            return stage.stream.overview['style'], stage.stream.overview['filter'], len(stage.cards()), bool(stage.thumbnails())
        want = {('--style', 'workspaces'): ('workspaces', 'all-workspaces', 4, True), ('--style', 'windows'): ('windows', 'all-workspaces', 4, False),
                ('--style', 'switcher'): ('switcher', 'all-workspaces', 4, False),
                ('--style', 'windows', '--filter', 'current-workspace'): ('windows', 'current-workspace', 1, False)}
        for first in want:
            for second in want:
                stage.overview('open', *first)
                assert says() == want[first], (first, says())
                stage.overview('close')
                assert stage.stream.overview is None, first
                stage.overview('open', *second)
                assert says() == want[second], f'{second} while {first} closes: {says()}'
                stage.ipc('config', 'overview.animation', 'none')  # the next pair starts without an Overview
                stage.overview('close')
                stage.ipc('config', 'overview.animation', 'slow')


def band():
    """In a picture there is no black edge of a private window in the glass beside it: of a card, or of the Overview."""
    config = 'config{["blur.enabled"] = true, ["blur.passes"] = 2, ["blur.radius"] = 4, ["blur.noise"] = 0}\nrule("w1", {private = "hide"})\n'
    for style, extra in (('workspaces', 'rule("w2", {blur = true, opacity = 0.5})\n'), ('switcher', '')):
        with OverviewStage(shown='a1', config=config + extra, style=style, blur=not extra, dim_color='#00000040') as stage:
            stage.start('wall')('layer', 'wall', 'background', '0')
            stage.overview()
            stage.wait(lambda: 'w2' in stage.cards(), 'the cards')
            boxes = stage.cards() if extra else {name: window['box'] for name, window in stage.windows().items()}
            private, box = boxes['w1'], boxes['w2']
            y = box['y'] + box['height'] // 2 if extra else 8
            step = 1 if box['x'] > private['x'] else -1
            edge = box['x'] if step > 0 else box['x'] + box['width'] - 1

            def side():
                return [int(stage.look('HEADLESS-1', edge + step * i, y, 1, 1)[:2], 16) for i in (4, 8, 16, 100)]
            stage.until(lambda: min(side()) >= side()[-1] - 8 > 0, lambda: f'an even glass beside the private window, {style}: {side()}')


def result(row):
    try:
        row()
    except AssertionError as error:
        return f'{row.__name__}: {error}'


ROWS = (bar, clicks, search, dark, rows, cursor, swap, changes, bigger, glass, look, corners, settings, moves, glide, zoom, again, other, band)
with ThreadPoolExecutor() as pool:
    failed = [error for error in pool.map(result, [row for row in ROWS if row.__name__ in (sys.argv[1:] or [r.__name__ for r in ROWS])]) if error]
assert not failed, '\n'.join(failed)
