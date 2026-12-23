#!/usr/bin/env python3
"""The owner's two machines in the event stream: which section each workspace has on each screen. The configs
have the workspaces of the real ones, and made-up monitors."""
import os
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

ALL = '1234567890'
# For each screen: whether its workspaces wait for it (park) or go to the first one, and their names in order.
LAPTOP = {'laptop': ('park', ALL), 'primary': ('collapse', ALL), 'secondary': ('collapse', ALL)}
WORKSTATION = {'primary': ('park', '123450'), 'secondary': ('collapse', '4560'),
               'reference': ('collapse', '457890')}


def config(screens, more):
    lines = [f'monitor("Acme:{screen}:1", {{name = "{screen}"}})' for screen in screens]
    first = next(iter(screens))
    for name in ALL:
        lists = [f'{{"{screen}"}}' if policy == 'park' else f'{{"{screen}", "{first}"}}'
                 for screen, (policy, names) in screens.items() if name in names]
        lines.append(f'workspace("{name}", {", ".join(lists)})')
    return '\n'.join(lines + more) + '\n'


def layout(stream):
    """The sections of each workspace: the name of each one, by screen. And the order on each screen."""
    screens = {s['id']: s['name'] for s in stream.screens.values()}
    workspaces = {w['name']: {} for w in stream.workspaces.values()}
    assert len(workspaces) == len(stream.workspaces), 'two workspaces with one name'
    order = {}
    for s in sorted(stream.sections.values(), key=lambda s: s['order']):
        if s['screen'] is None:
            continue
        workspaces[stream.workspaces[str(s['workspace'])]['name']][screens[s['screen']]] = s['name']
        order.setdefault(screens[s['screen']], []).append(s['name'])
    return workspaces, {screen: ''.join(names) for screen, names in order.items()}


def check(screens_of, more=(), waits=()):
    """waits: the workspaces of a screen that is not there."""
    edid = Path(os.environ['TMPDIR'], 'edid')
    first, *others = screens_of
    edid.write_text(f'DP-1 Acme {first} 1')
    with Session(config(screens_of, list(more)), FAKE_EDID=str(edid), LD_PRELOAD=os.environ['FAKE_EDID_SO'],
                 WLR_HEADLESS_OUTPUTS='1') as session:
        for number, screen in enumerate(others, 2):
            edid.write_text(f'DP-{number} Acme {screen} 1')
            session.signal(signal.SIGUSR2)
        stream = Stream(session)
        stream.apply()
        workspaces, order = layout(stream)
        want = {name: {screen: name for screen, (_, names) in screens_of.items() if name in names} for name in ALL}
        want |= {name: {} for name in waits}
        assert workspaces == want, f'{workspaces}, not {want}'
        assert order == {screen: names for screen, (_, names) in screens_of.items()}, order
        # One key shows a workspace on each of its screens, and leaves the others alone.
        for name in ALL:
            was = {s['screen']: s['name'] for s in stream.sections.values() if s['shown']}
            session.ipc('workspace', '-a', name)
            session.ipc('query', '-M')
            stream.catch_up()
            names = {s['id']: s['name'] for s in stream.screens.values()}
            shown = {s['screen']: s['name'] for s in stream.sections.values() if s['shown']}
            assert shown == {id: name if name in screens_of[names[id]][1] else was[id] for id in names}, (name, was, shown)


if os.environ['BUNDLED']:
    sys.exit(77)  # the names of the monitors come from a preload, which needs the shared wlroots
check(LAPTOP, ['monitor("Acme:crt:1", {name = "crt"})', 'workspace("11", {"crt"})'], ['11'])
check(WORKSTATION)
