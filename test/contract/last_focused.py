#!/usr/bin/env python3
"""The selector `last` of a desktop and of a monitor is the one that had the focus before (docs/ipc.md 4)."""
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, Session  # noqa: E402

# Each screen shows the first of its desktops at the start, and the first screen has the focus.
CONFIG = ''.join(f'monitor("unknown:unknown:HEADLESS-{i}", {{name = "{screen}", desktop = {{"{screen}1", "{screen}2"}}}})\n'
                 for i, screen in enumerate('abc', 1))
PARK = 'role("side", {identity = "unknown:unknown:HEADLESS-3", policy = "park"})\n'
GROUP = ''.join(f'role("{screen}", {{identity = "unknown:unknown:HEADLESS-{i}"}})\n' for i, screen in enumerate('ab', 1))
GROUP += 'group("both", {a = "a2", b = "b2"})\n'
# Then each `last` takes the focus to the next desktop of the list; None: there is none, and the focus stays.
ROWS = {
    'never another desktop': ('', '', [None]),
    'back and forth': ('', 'desktop a2', ['a1', 'a2', 'a1']),
    'the same one again is no other one': ('', 'desktop a2, desktop a2', ['a1', 'a2']),
    'on another screen': ('', 'desktop b2', ['a1', 'b2', 'a1']),
    'only the screen changed': ('', 'monitor b', ['a1', 'b1', 'a1']),
    'a screen in between': ('', 'monitor b, monitor a, desktop a2', ['a1', 'a2']),
    'what a screen showed before is not what had the focus': ('', 'monitor b, monitor c, desktop b2', ['c1', 'b2']),
    'it is removed': ('', 'desktop b1, desktop a2, desktop a1, remove a2', ['b1', 'a1']),
    'the focused one is removed': ('', 'desktop b1, desktop a2, desktop a1, remove a1', ['b1', 'a2']),
    'the focus came to it because a screen went': ('', 'desktop b1, desktop c1, unplug, desktop a2', ['b1', 'a2']),
    'its screen is away and it is a guest': ('', 'desktop c2, desktop a2, unplug', ['c2', 'a2']),
    'its screen is away and it is parked': (PARK, 'desktop b2, desktop c2, desktop a1, unplug', ['b2', 'a1']),
    'the screen of the focused one goes': ('', 'desktop b1, desktop c1, unplug', ['c1', 'b1']),
    'a group is one, also when the screen changes': (GROUP, 'desktop c1, desktop a2, monitor b', ['c1', 'b2', 'c1']),
    'only what is there comes back with its screen': (PARK, 'desktop c2, desktop a2, unplug, plug', ['c2', 'a2']),
}
SCREENS = {
    'never another screen': ('', '', [None]),
    'another desktop is no other screen': ('', 'desktop a2', [None]),
    'back and forth': ('', 'monitor b', ['a', 'b', 'a']),
    'through a desktop': ('', 'desktop c2, desktop b2', ['c', 'b']),
    'it is away': (PARK, 'monitor b, monitor c, monitor a, unplug', ['b', 'a']),
    'the only other one is away': (PARK, 'monitor c, monitor a, unplug', [None]),
}


def walk(kind, config, steps, expected):
    with Session(CONFIG + config, WLR_HEADLESS_OUTPUTS='3') as session:
        def focused():
            return session.ipc('query', '-D' if kind == 'desktop' else '-M', f'-{kind[0]}', 'focused').strip()

        for step in filter(None, steps.split(', ')):
            verb, *name = step.split()
            if name:
                session.ipc(*(['desktop', *name, '-r'] if verb == 'remove' else [verb, '-f', *name]))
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
    for name, (config, steps, expected) in rows.items():
        came = walk(kind, config, steps, expected)
        if came != expected:
            wrong.append(f'{kind}: {name}: {came}, not {expected}')
assert not wrong, '\n' + '\n'.join(wrong)
