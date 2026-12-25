#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""What a rule or the user gives a window goes along when the window changes its place (shale-abk6.6)."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed  # noqa: E402
from stage import Stage  # noqa: E402

CONFIG = '''
workspace("shown", {"HEADLESS-1"}) workspace("hidden", {"HEADLESS-1"})
config("blur.enabled", true)
rule("a", {opacity = 0.4, corner = 9, border = "off", layer = "above"})
rule("b", {blur = "on", opacity = 0.7})
rule("starts-hidden", {state = "scratch", border = "off", layer = "above", marked = true})
'''
# a and b are side by side on the shown subspace, c is on a hidden one.
MOVES = [
    ('swap', 'node a -s b'),
    ('swap with a hidden subspace', 'node a -s c'),
    ('rotate the windows forward', 'node a -C forward'),
    ('rotate the windows back', 'node a -C backward'),
    ('drop on an edge', 'node a -D b east'),
    ('swap the subspaces', 'ipc subspace shown -s hidden'),
    ('to another subspace', 'node a -w hidden'),
    ('float', 'node a -t floating'),
    ('back to a tile', 'node a -t tiled'),
    ('scratchpad and back', 'node a -f; ipc scratchpad move pad; ipc scratchpad toggle pad; ipc scratchpad move'),
]

with Stage(CONFIG) as stage:
    def traits():
        return {name: {key: stage.root(w['id'])[key] for key in ('effects', 'layer', 'flags')} for name, w in stage.windows().items()}

    stage.ipc('subspace', '-f', 'shown')
    for name in 'abc':
        stage.open(name)
    stage.do('node c -w hidden; node a -g marked=on; node b -g locked=on')
    want = traits()
    assert want['a'] != want['b'] != want['c'] != want['a'], want
    wrong = []
    for what, steps in MOVES:
        try:
            stage.do(steps)
        except Failed as error:
            wrong.append(f'{what}: {error}')
            continue
        got = traits()
        wrong += [f'{what}: {name} has {got.get(name)}, not {want[name]}' for name in want if got.get(name) != want[name]]
        want = got  # the next row checks its own move only
    # A window that opens in the scratchpad has its first cell only after move.
    client = stage.start('hidden')
    client('open', 'starts-hidden')
    stage.do('ipc scratchpad toggle starts-hidden; ipc scratchpad move')
    got = traits()['starts-hidden']
    if (got['layer'], got['flags']) != ('above', ['marked', 'borderless']):
        wrong.append(f'opens in the scratchpad: {got}')
    client('list')  # what a taskbar reads
    listed = sorted(event.split()[1] for event in client.events if event.startswith('listed '))
    if listed != ['a', 'b', 'c', 'starts-hidden']:
        wrong.append(f'the window list has {listed}')
    assert not wrong, '\n'.join(wrong)
