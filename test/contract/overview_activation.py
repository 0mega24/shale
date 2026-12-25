#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The Overview ends in the right window, on the right monitor, and each monitor shows the right subspace.

The windows A, B and C are on the subspaces a, b and d. c is empty, and d is on the second monitor."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import FAKES, Stage  # noqa: E402

CONFIG = 'for n in ("abc"):gmatch(".") do workspace(n, {"HEADLESS-1"}) end workspace("d", {"HEADLESS-2", "any"})'
PANELS, SWITCH = 'ipc overview open --style workspaces', 'ipc overview open --style switcher'
TAB, ENTER, ESCAPE = 'key 15', 'key 28', 'key 1'
# The steps (Stage.do), the focused window, and what each monitor shows: the focused one has the star.
ROWS = [
    ('enter takes the next card', f'node A -f; {PANELS}; {TAB}; {ENTER}', 'B', '*b d'),
    ('escape', f'{PANELS}; {TAB}; {ESCAPE}', 'B', '*b d'),
    ('a click beside the cards', f'{PANELS}; {TAB}; move 5 5; press; release', 'B', '*b d'),
    ('enter on an empty subspace', f'ipc subspace -f c; {PANELS}; {ENTER}', 'A', '*a d'),
    ('a click on the only card of a monitor',
     f'{PANELS} --filter current-workspace; move 1920 360; press; release', 'C', 'a *d'),
    ('the release of super after two steps',
     f'node B -f; node A -f; hand: key 125 1; {SWITCH}; {SWITCH}; hand: key 125 0', 'C', 'a *d'),
    ('escape from the switch', f'{SWITCH}; {ESCAPE}', 'C', 'a *d'),
    ('the selected window closes', f'{PANELS}; C: close C; look HEADLESS-1 0 0 1 1; {ENTER}', 'A', '*a d'),
    ('its monitor goes', f'ipc subspace -f d; C: open C; {PANELS}; {TAB}; monitors SIGHUP 1; {ESCAPE}', 'A', '*a'),
    ('after that', f'{PANELS}; {TAB}; {ENTER}', 'B', '*b'),
    ('a monitor comes', f'node A -f; {PANELS}; monitors SIGUSR2 2; {TAB}; {ENTER}', 'B', '*b d'),
]
ON_C, BESIDE = f'{PANELS} --filter current-workspace; fake pen in .75 .5', f'{PANELS}; {TAB}; fake pen in .002 .005'
PEN = [
    ('a pen on the card of the other monitor', f'node B -f; {ON_C}; fake pen down .75 .5; fake pen up .75 .5; fake pen out', 'C', 'b *d'),
    ('a pen beside the cards', f'node B -f; {BESIDE}; fake pen down .002 .005; fake pen up .002 .005; fake pen out', 'B', '*b d'),
    ('a pen over a card, and enter', f'{ON_C}; fake pen out; {ENTER}', 'C', 'b *d'),
    ('a pen that goes away while it holds a card', f'node B -f; {ON_C}; fake pen down .75 .5; fake pen out; fake pen in .75 .5; '
     f'fake pen up .75 .5; fake pen out; {ESCAPE}', 'B', '*b d'),
]


def ends(stage):
    state = stage.state()
    if state.overview:
        return 'the Overview is open'
    focus = state.windows.get(str(state.focus['window']))
    shown = {space['monitor']: space for space in state.subspaces.values() if space['shown']}
    return (focus and focus['visible'] and focus['app_id'],
            ' '.join('*' * (id == state.focus['monitor']) + shown[id]['name']
                     for id in sorted(shown, key=lambda id: state.monitors[str(id)]['box']['x'])))


with Stage(CONFIG) as stage:
    stage.named['hand'] = stage.hand
    for name, subspace in ('Aa', 'Bb', 'Cd'):
        stage.ipc('subspace', '-f', subspace)
        stage.open(name)
    for what, steps, *want in ROWS + PEN * FAKES:
        stage.do(steps)
        stage.capture()  # the close ends with a frame, and an open before that turns it around
        stage.wait(lambda: ends(stage) == tuple(want), lambda: f'{what}: {ends(stage)}, not {want}')
