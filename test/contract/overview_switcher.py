#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The Overview in the style `switcher`: one line of cards on the focused monitor alone, by last use, so that a press and a
release go back to the window before. Two monitors of another size stand beside each other."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import Stage  # noqa: E402

NAME = 40  # the default of overview.workspace_label_height: a shell writes the name of a window below its card
RING = 4
CONFIG = '''config{["animation.profile"] = "none", ["overview.animation"] = "none", ["overview.dim_color"] = "#000000FF"}
animation("slow", {open = {duration_ms = 1}, close = {duration_ms = 60000}})
monitor("unknown:unknown:HEADLESS-1", {name = "left", mode = "1920x1200", position = {0, 0}})
monitor("unknown:unknown:HEADLESS-2", {name = "right", mode = "1280x720", position = {1920, 0}})
workspace("a", {"left"}) workspace("b", {"left"}) workspace("empty", {"left"}) workspace("c", {"right", "left"}) workspace("d", {"right", "left"})
workspace("pair", {"left"}, {"right", "left"}) workspace("both", {"left"}, {"right", "left"})
config_for("both", "layout.span", true)
rule("later", {workspace = "d"}) rule("latest", {workspace = "d"})
'''
OPEN, HERE = 'ipc overview open --style switcher', 'ipc overview open --style switcher --filter current-workspace'
SHUT, HOLD, RELEASE = 'ipc overview close', 'hand: key 125 1', 'hand: key 125 0'
USED = 'node A -f; node D -f; node C -f; node B -f'  # the last one last

# The steps, the line from left to right, and the selected card. Without a line the switcher is gone, and it is the focus.
ORDER = [
    ('by last use, and the second is selected', f'{USED}; {HOLD}; {OPEN}', 'B C D A', 'C'),
    ('each call goes on by one', OPEN, 'B C D A', 'D'),
    ('the release takes it', RELEASE, '', 'D'),
    ('a press and a release go back', f'{HOLD}; {OPEN}; {RELEASE}', '', 'B'),
    ('and back again', f'{HOLD}; {OPEN}; {RELEASE}', '', 'D'),
    ('from the last to the first', f'{USED}; {OPEN}; {OPEN}; {OPEN}; {OPEN}', 'B C D A', 'B'),
    ('the other way round', f'{SHUT}; {OPEN} --reverse', 'B C D A', 'A'),
    ('no window has the focus: the one used last is first', f'{SHUT}; ipc subspace -f empty; {OPEN}', 'B C D A', 'B'),
    ('those that nobody saw are last', f'{SHUT}; {USED}; later: open later; later: open latest; {OPEN}', 'B C D A later latest', 'C'),
    ('a number key counts as a use', f'{SHUT}; {USED}; ipc subspace -f c; {OPEN}', 'D B C A later latest', 'B'),
    ('one app', f'{SHUT}; {USED}; {OPEN} --filter current-app', 'B', 'B'),
    ('the next one while the pictures still fly', f'{SHUT}; {USED}; ipc config overview.animation slow; {HOLD}; {OPEN}; {RELEASE}; '
     f'{HOLD}; {OPEN}', 'C B D A later latest', 'B'),
    ('its release', f'{RELEASE}; ipc config overview.animation none', '', 'B'),
]
FILTER = [
    ('not what the other monitor shows', f'{SHUT}; {USED}; {HERE}', 'B A', 'A'),
    ('the same from the other monitor', f'{SHUT}; node D -f; {HERE}', 'D', 'D'),
    ('a workspace with a part on each monitor', f'{SHUT}; ipc subspace -f left/pair; P: open P; ipc subspace -f right/pair; Q: open Q; {HERE}', 'Q', 'Q'),
    ('one that spans them', f'{SHUT}; ipc subspace -f left/both; X: open X; Y: open Y; {HERE}', 'Y X', 'X'),
]
# The steps, and the monitor with the line.
PLACES = [
    ('the left monitor', f'{SHUT}; {USED}; {OPEN}', 'left'),
    ('the right one', f'{SHUT}; node D -f; {OPEN}', 'right'),
    ('no gap to the edge', f'{SHUT}; ipc config overview.outer_gap 0; {OPEN}', 'right'),
    ('one flat window, and no gap', f'{SHUT}; {HERE}', 'right'),
    ('a scaled one', f'{SHUT}; ipc config overview.outer_gap 32; ipc monitor right --scale 1.25; {OPEN}', 'right'),
    ('a turned one', f'{SHUT}; ipc monitor right --transform 90; {OPEN}', 'right'),
    ('the monitor with the focus while the pictures still fly', f'{SHUT}; ipc monitor right --transform normal --scale 1; node D -f; node B -f; '
     f'ipc config overview.animation slow; {HOLD}; {OPEN}; {RELEASE}; hand: sync; {OPEN}; ipc config overview.animation none', 'right'),
    ('below a bar', f'{SHUT}; {USED}; bar: layer bar top 32; {OPEN}', 'left'),
    ('a monitor that is turned off while it is open', f'{SHUT}; node D -f; {OPEN}; ipc monitor right --enabled false', 'left'),
]


def line(stage):
    names = {id: w['app_id'] for id, w in stage.state().windows.items()}
    return sorted((card['box']['x'], names[id], card['box']) for id, card in stage.state().cards.items())


def misplaced(stage, name):
    """What of the line is not on this monitor alone, with the ring and the name of each card."""
    area = next(m for m in stage.state().monitors.values() if m['name'] == name)['area']
    if not line(stage):
        return 'there is no line'
    for _, window, box in line(stage):
        if not (box['x'] - RING >= area['x'] and box['x'] + box['width'] + RING <= area['x'] + area['width'] and
                box['y'] - RING >= area['y'] and box['y'] + box['height'] + NAME <= area['y'] + area['height']):
            return f'{window} at {box}, not in {area}'
    for other in stage.state().monitors.values():
        if other['in_use'] and other['name'] != name:
            color = stage.look(other['connector'], 0, 0, *(int(other['box'][side]) for side in ('width', 'height')))
            if color != '000000':
                return f'{other["name"]} shows {color}, not only the dark'
    return None


with Stage(CONFIG) as stage:
    stage.named['hand'] = stage.hand
    for name, subspace in ('Aa', 'Ba', 'Cb', 'Dc'):
        stage.ipc('subspace', '-f', subspace)
        stage.open(name)
    for name in ('later', 'P', 'Q', 'X', 'Y', 'bar'):
        stage.start(name)
    for what, steps, cards, chosen in ORDER + FILTER:
        stage.do(steps)
        stage.settle()
        overview = stage.state().overview
        got = (' '.join(name for _, name, _ in line(stage)),
               stage.state().windows[str(overview['selected'])]['app_id'] if overview else stage.focused())
        assert got == (cards, chosen), f'{what}: {got}, not {(cards, chosen)}'
    for what, steps, monitor in PLACES:
        stage.do(steps)
        area = next(m for m in stage.state().monitors.values() if m['name'] == monitor)['area']
        stage.measure()
        stage.move(area['x'] + 5, area['y'] + 5)  # nothing of the cursor is on the other monitor
        stage.until(lambda: not misplaced(stage, monitor), lambda: f'{what}: {misplaced(stage, monitor)}')
    # All hidden windows are of the other monitor: their frames come with those of the monitor of the cards.
    stage.do(f'{SHUT}; ipc monitor right --enabled true; C: close C; P: close P; X: close X; node B -f; {OPEN}')
    hidden = {window['monitor']['name'] for window in stage.windows().values() if not window['visible']}
    assert hidden == {'right'}, hidden
    stage.do('still; forget; later: draw later; heard later frame later')
