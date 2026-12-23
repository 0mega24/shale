#!/usr/bin/env python3
"""The selector `last` of a desktop and of a monitor is the one that had the focus before (docs/ipc.md 4)."""
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, Session  # noqa: E402

# Each screen shows the first of its desktops at the start, and the first screen has the focus.
NAMES = ''.join(f'monitor("unknown:unknown:HEADLESS-{i}", {{name = "{screen}"}})\n' for i, screen in enumerate('abc', 1))
LINES = {f'{screen}{i}': f'workspace("{screen}{i}", {{"{screen}", "any"}})\n' for screen in 'abc' for i in (1, 2)}
PARK = {name: f'workspace("{name}", {{"c"}})\n' for name in ('c1', 'c2')}
BOTH = {'a2': 'workspace("both", {"a"}, {"b"})\n', 'b2': ''}
# Then each `last` takes the focus to the next desktop of the list; None: there is none, and the focus stays.
ROWS = {
    'never another desktop': ({}, '', [None]),
    'back and forth': ({}, 'desktop a2', ['a1', 'a2', 'a1']),
    'the same one again is no other one': ({}, 'desktop a2, desktop a2', ['a1', 'a2']),
    'on another screen': ({}, 'desktop b2', ['a1', 'b2', 'a1']),
    'only the screen changed': ({}, 'monitor b', ['a1', 'b1', 'a1']),
    'a screen in between': ({}, 'monitor b, monitor a, desktop a2', ['a1', 'a2']),
    'what a screen showed before is not what had the focus': ({}, 'monitor b, monitor c, desktop b2', ['c1', 'b2']),
    'it is removed': ({}, 'desktop b1, desktop a2, desktop a1, remove a2', ['b1', 'a1']),
    'the focused one is removed': ({}, 'desktop b1, desktop a2, desktop a1, remove a1', ['b1', 'a2']),
    'the focus came to it because a screen went': ({}, 'desktop b1, desktop c1, unplug, desktop a2', ['b1', 'a2']),
    'its screen is away and it is a guest': ({}, 'desktop c2, desktop a2, unplug', ['c2', 'a2']),
    'its screen is away and it is parked': (PARK, 'desktop b2, desktop c2, desktop a1, unplug', ['b2', 'a1']),
    'the screen of the focused one goes': ({}, 'desktop b1, desktop c1, unplug', ['c1', 'b1']),
    'the parts of a workspace are one, also when the screen changes': (BOTH, 'desktop c1, desktop both, monitor b', ['c1', 'both', 'c1']),
    'only what is there comes back with its screen': (PARK, 'desktop c2, desktop a2, unplug, plug', ['c2', 'a2']),
}
SCREENS = {
    'never another screen': ({}, '', [None]),
    'another desktop is no other screen': ({}, 'desktop a2', [None]),
    'back and forth': ({}, 'monitor b', ['a', 'b', 'a']),
    'through a desktop': ({}, 'desktop c2, desktop b2', ['c', 'b']),
    'it is away': (PARK, 'monitor b, monitor c, monitor a, unplug', ['b', 'a']),
    'the only other one is away': (PARK, 'monitor c, monitor a, unplug', [None]),
}


def walk(kind, changed, steps, expected):
    lines = LINES | changed
    with Session(NAMES + ''.join(lines.values()), WLR_HEADLESS_OUTPUTS='3') as session:
        def focused():
            return session.ipc('query', '-D' if kind == 'desktop' else '-M', f'-{kind[0]}', 'focused').strip()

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
for kind, rows in (('desktop', ROWS), ('monitor', SCREENS)):
    for name, (changed, steps, expected) in rows.items():
        came = walk(kind, changed, steps, expected)
        if came != expected:
            wrong.append(f'{kind}: {name}: {came}, not {expected}')
assert not wrong, '\n' + '\n'.join(wrong)
