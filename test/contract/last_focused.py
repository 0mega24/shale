#!/usr/bin/env python3
"""The selector `last` of a subspace and of a monitor is the one that had the focus before (docs/ipc.md 4)."""
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, Session  # noqa: E402

# Each monitor shows the first of its subspaces at the start, and the first monitor has the focus.
NAMES = ''.join(f'monitor("unknown:unknown:HEADLESS-{i}", {{name = "{monitor}"}})\n' for i, monitor in enumerate('abc', 1))
LINES = {f'{monitor}{i}': f'workspace("{monitor}{i}", {{"{monitor}", "any"}})\n' for monitor in 'abc' for i in (1, 2)}
PARK = {name: f'workspace("{name}", {{"c"}})\n' for name in ('c1', 'c2')}
BOTH = {'a2': 'workspace("both", {"a"}, {"b"})\n', 'b2': ''}
# Then each `last` takes the focus to the next subspace of the list; None: there is none, and the focus stays.
ROWS = {
    'never another subspace': ({}, '', [None]),
    'back and forth': ({}, 'subspace a2', ['a1', 'a2', 'a1']),
    'the same one again is no other one': ({}, 'subspace a2, subspace a2', ['a1', 'a2']),
    'on another monitor': ({}, 'subspace b2', ['a1', 'b2', 'a1']),
    'only the monitor changed': ({}, 'monitor b', ['a1', 'b1', 'a1']),
    'a monitor in between': ({}, 'monitor b, monitor a, subspace a2', ['a1', 'a2']),
    'what a monitor showed before is not what had the focus': ({}, 'monitor b, monitor c, subspace b2', ['c1', 'b2']),
    'it is removed': ({}, 'subspace b1, subspace a2, subspace a1, remove a2', ['b1', 'a1']),
    'the focused one is removed': ({}, 'subspace b1, subspace a2, subspace a1, remove a1', ['b1', 'a2']),
    'the focus came to it because a monitor went': ({}, 'subspace b1, subspace c1, unplug, subspace a2', ['b1', 'a2']),
    'its monitor is away and it is a guest': ({}, 'subspace c2, subspace a2, unplug', ['c2', 'a2']),
    'its monitor is away and it is parked': (PARK, 'subspace b2, subspace c2, subspace a1, unplug', ['b2', 'a1']),
    'the monitor of the focused one goes': ({}, 'subspace b1, subspace c1, unplug', ['c1', 'b1']),
    'the parts of a workspace are one, also when the monitor changes': (BOTH, 'subspace c1, subspace both, monitor b', ['c1', 'both', 'c1']),
    'a part that nobody opened so far': ({'a2': 'workspace("a1", {"any"})\n'}, 'subspace next', [None]),
    'only what is there comes back with its monitor': (PARK, 'subspace c2, subspace a2, unplug, plug', ['c2', 'a2']),
}
MONITORS = {
    'never another monitor': ({}, '', [None]),
    'another subspace is no other monitor': ({}, 'subspace a2', [None]),
    'back and forth': ({}, 'monitor b', ['a', 'b', 'a']),
    'through a subspace': ({}, 'subspace c2, subspace b2', ['c', 'b']),
    'it is away': (PARK, 'monitor b, monitor c, monitor a, unplug', ['b', 'a']),
    'the only other one is away': (PARK, 'monitor c, monitor a, unplug', [None]),
}


def walk(kind, changed, steps, expected):
    lines = LINES | changed
    with Session(NAMES + ''.join(lines.values()), WLR_HEADLESS_OUTPUTS='3') as session:
        def focused():
            return session.ipc('query', '--subspaces' if kind == 'subspace' else '-M', '-w' if kind == 'subspace' else '-m', 'focused').strip()

        for step in filter(None, steps.split(', ')):
            verb, *name = step.split()
            if verb == 'remove':
                del lines[name[0]]
                (session.path/'config/shale/init.lua').write_text(NAMES + ''.join(lines.values()))
                session.signal(signal.SIGUSR1)
            elif name:
                session.ipc(verb, '-f', *name)
            else:
                session.signal(signal.SIGHUP if verb == 'unplug' else signal.SIGUSR2)
        came = []
        for _ in expected:
            before = focused()
            try:
                session.ipc(kind, '-f', 'last')
                came.append(focused())
            except Failed as error:
                assert f'no such {kind}' in str(error) and focused() == before, error
                came.append(None)
        return came


wrong = []
for kind, rows in (('subspace', ROWS), ('monitor', MONITORS)):
    for name, (changed, steps, expected) in rows.items():
        came = walk(kind, changed, steps, expected)
        if came != expected:
            wrong.append(f'{kind}: {name}: {came}, not {expected}')
assert not wrong, '\n' + '\n'.join(wrong)
