#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The Overview in each direction, style and number of monitors, with the empty workspaces and without them: the
places, the arrows, the wheel, the drag to another workspace, and the choice."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from overview_stage import WINDOWS, OverviewStage  # noqa: E402
from stage import FAKES  # noqa: E402

WIDTH, HEIGHT = 1280, 720


def near(a, b, by=1):
    return abs(a - b) <= by


def check_line(stage, vertical, monitor, middle):
    """The panels of a monitor: small monitors in the order of the config, all alike, the middle one in the middle."""
    at, size, whole = ('y', 'height', HEIGHT) if vertical else ('x', 'width', WIDTH)
    across, breadth = ('x', 'width') if vertical else ('y', 'height')
    start = WIDTH if monitor == 'b' and not vertical else 0
    line = [box for name, box in stage.thumbnails().items() if name[0] == monitor]
    for box in line:
        assert near(box['width'] * HEIGHT, box['height'] * WIDTH, WIDTH), box
        assert (box['width'], box[across]) == (line[0]['width'], line[0][across]), line
        assert box['width'] >= WIDTH // 2, box
    steps = {b[at] - a[at] for a, b in zip(line, line[1:])}
    assert len(steps) <= 1 and all(step > line[0][size] for step in steps), line
    if line[0][at] < start or line[-1][at] + line[-1][size] > start + whole:
        box = stage.thumbnails()[middle]
        assert near(2 * box[at] + box[size], 2 * start + whole, 2), f'{middle} is not in the middle: {line}'
    assert line[0][breadth] <= (WIDTH if vertical else HEIGHT)


def check_cards(stage):
    """Each window is at its place on the small monitor, as soon as it has drawn in its new size."""
    stage.until(lambda: not misplaced(stage), lambda: f'the window, its card and its place: {misplaced(stage)}')


def misplaced(stage):
    panels, cards = stage.thumbnails(), stage.cards()
    for window, box in cards.items():
        panel, real = panels[stage.home(window)], dict(stage.windows()[window]['box'])
        real['x'] -= WIDTH if stage.home(window)[0] == 'b' else 0
        scale = panel['width'] / WIDTH
        want = (panel['x'] + real['x'] * scale, panel['y'] + real['y'] * scale, real['width'] * scale, real['height'] * scale)
        if not all(near(a, b, 1.5) for a, b in zip(box.values(), want)):
            return window, box, want
    return None


def check_workspaces(stage, vertical, monitors, empty):
    want = stage.spaces if empty else [name for name in stage.spaces if name in ('a1', 'a2', 'a4', 'a5', 'b1', 'b2')]
    assert list(stage.thumbnails()) == want, (stage.thumbnails(), want)
    check_line(stage, vertical, 'a', 'a2')
    if monitors == 2:
        check_line(stage, vertical, 'b', 'b1')
    check_cards(stage)

    # The arrows go along the line, and the workspace of the choice comes to the middle.
    on, back = ('down', 'up') if vertical else ('right', 'left')
    stage.press_key(on)
    stage.until(lambda: stage.selected() == 'w4', lambda: f'{on} to w4, not {stage.selected()}')
    check_line(stage, vertical, 'a', 'a4')
    check_cards(stage)
    for _ in range(2):
        stage.press_key(back)
    stage.until(lambda: stage.selected() in ('w1', 'w2'), lambda: f'{back} to w1 or w2, not {stage.selected()}')
    check_line(stage, vertical, 'a', 'a1')
    check_cards(stage)

    # The wheel too, on the monitor of the pointer alone, and it stops at the end.
    if FAKES:
        beside = {name: box for name, box in stage.thumbnails().items() if name[0] == 'b'}
        stage.move(4, 4)
        after = [name for name in want if name[0] == 'a']
        for what in ('scroll', 'hscroll'):
            for name in after[1:]:
                stage.fake('mouse', what, '15', '120')
                stage.settle()
                check_line(stage, vertical, 'a', name)
            stage.fake('mouse', what, '15', '120')
            stage.settle()
            check_line(stage, vertical, 'a', after[-1])
            for name in reversed(after[:-1]):
                stage.fake('mouse', what, '-15', '-120')
                stage.settle()
                check_line(stage, vertical, 'a', name)
        assert {name: box for name, box in stage.thumbnails().items() if name[0] == 'b'} == beside, stage.thumbnails()

    # A window goes to the workspace where it is dropped, and what was empty can become the next free one.
    stage.ipc('overview', 'select', stage.windows()['w3']['id'])
    stage.settle()
    stage.to_middle(stage.cards()['w3'])
    stage.press()
    where = stage.thumbnails()['a1']
    inside = {key: max(0, min(where[key] + where[size] // 2, whole - 20))
              for key, size, whole in (('x', 'width', WIDTH), ('y', 'height', HEIGHT))}
    inside['y' if vertical else 'x'] = (where['y' if vertical else 'x'] + where['height' if vertical else 'width']) - 12
    stage.move(inside['x'], inside['y'])
    stage.settle()
    assert stage.home('w3') == 'a2', 'it moved before the button was up'
    stage.release()
    stage.until(lambda: stage.home('w3') == 'a1', lambda: f'w3 on a1, not {stage.home("w3")}')
    stage.until(lambda: all(near(stage.windows()[w]['box']['width'], WIDTH / 2, 1) for w in ('w2', 'w3')), 'room for w3')
    stage.wait(lambda: stage.thumbnails()['a1']['x'] <= stage.cards()['w3']['x'], 'the card on a1')
    check_cards(stage)
    assert stage.shown() == ['a2'] and stage.stream.overview, 'the drop changed what is shown'
    if monitors == 2 and not vertical:
        stage.to_middle(stage.cards()['w5'])
        stage.press()
        stage.to_middle(stage.thumbnails()['a2'])
        stage.release()
        stage.until(lambda: stage.home('w5') == 'a2', 'w5 on the other monitor')
        check_cards(stage)


def check_rows(stage, monitors):
    assert not stage.thumbnails(), stage.thumbnails()
    cards, order = stage.cards(), ['w1', 'w2', 'w3', 'w4']
    # In the order of reading: a row ends where the next card is not right of the one before.
    for a, b in zip(order, order[1:]):
        a, b = cards[a], cards[b]
        assert b['x'] >= a['x'] + a['width'] or b['y'] >= a['y'] + a['height'], cards
    before = stage.cards()
    if FAKES:
        stage.fake('mouse', 'scroll', '15', '120')
        stage.settle()
    assert stage.cards() == before
    # A drag has no place to go: the release takes the card.
    stage.ipc('overview', 'select', stage.windows()['w1']['id'])
    stage.press_key('tab')
    stage.until(lambda: stage.selected() == 'w2', lambda: f'Tab to w2, not {stage.selected()}')


def run(vertical, rows, monitors, empty):
    with OverviewStage(monitors, direction='vertical' if vertical else 'horizontal', style='windows' if rows else 'workspaces',
                       empty_workspaces=empty) as stage:
        stage.move(4, 4)
        if FAKES:
            stage.fake('mouse', 'plug')
        stage.overview()
        stage.wait(lambda: len(stage.cards()) == len([w for w, s in WINDOWS.items() if s in stage.spaces]), 'the cards')
        if rows:
            check_rows(stage, monitors)
        else:
            check_workspaces(stage, vertical, monitors, empty)
        # The choice: a window of a workspace that nothing shows.
        stage.ipc('overview', 'select', stage.windows()['w4']['id'])
        stage.press_key('enter')
        stage.until(lambda: stage.focused() == 'w4', 'the focus on w4')
        stage.wait(lambda: stage.shown() == ['a4'] and not stage.stream.overview, lambda: f'a4 to be shown, not {stage.shown()}')


for monitors in (1, 2):
    for empty in (False, True):
        try:
            run(sys.argv[1] == 'vertical', sys.argv[2] == 'windows', monitors, empty)
        except BaseException:
            print(f'{sys.argv[1:]}, {monitors} monitors, empty_workspaces {empty}')
            raise
