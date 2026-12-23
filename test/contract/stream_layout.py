#!/usr/bin/env python3
"""The owner's two machines in the event stream: which section each workspace has on each screen. The configs
have the desktops, roles and groups of the real ones, and made-up monitors."""
import os
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

ALL = '1234567890'
# For each role: its policy, and its workspaces in the order of the screen.
LAPTOP = {'laptop': ('park', ALL), 'primary': ('collapse', ALL), 'secondary': ('collapse', ALL)}
WORKSTATION = {'primary': ('park', '123450'), 'secondary': ('collapse', '4560'),
               'reference': ('collapse', '457890')}


def config(roles, away):
    """away: the workspaces of a screen that is not there."""
    lines = []
    for role, (policy, names) in roles.items():
        lines.append(f'monitor("Acme:{role}:1", {{desktop = {{{", ".join(map(repr, names))}}}, name = "{role}"}})')
        lines.append(f'role("{role}", {{identity = "Acme:{role}:1", policy = "{policy}"}})')
    for name in ALL:
        members = ', '.join(f'{role} = "{name}"' for role, (_, names) in roles.items() if name in names)
        lines.append(f'group("{name}", {{{members}}})')
    return '\n'.join(lines + away) + '\n'


def layout(stream):
    """The sections of each workspace: the name of each one, by screen. And the order on each screen."""
    screens = {s['id']: s['name'] for s in stream.screens.values()}
    workspaces = {w['name']: {} for w in stream.workspaces.values()}
    assert len(workspaces) == len(stream.workspaces), 'two workspaces with one name'
    order = {}
    for s in sorted(stream.sections.values(), key=lambda s: s['order']):
        workspaces[stream.workspaces[str(s['workspace'])]['name']][screens[s['screen']]] = s['name']
        order.setdefault(screens[s['screen']], []).append(s['name'])
    return workspaces, {screen: ''.join(names) for screen, names in order.items()}


def check(roles, away, empty):
    edid = Path(os.environ['TMPDIR'], 'edid')
    first, *others = roles
    edid.write_text(f'DP-1 Acme {first} 1')
    with Session(config(roles, away), FAKE_EDID=str(edid), LD_PRELOAD=os.environ['FAKE_EDID_SO'],
                 WLR_HEADLESS_OUTPUTS='1') as session:
        for number, role in enumerate(others, 2):
            edid.write_text(f'DP-{number} Acme {role} 1')
            session.signal(signal.SIGUSR2)
        stream = Stream(session)
        stream.apply()
        workspaces, order = layout(stream)
        want = {name: {role: name for role, (_, names) in roles.items() if name in names} for name in ALL} | empty
        assert workspaces == want, f'{workspaces}, not {want}'
        assert order == {role: names for role, (_, names) in roles.items()}, order
        # One key shows a workspace on each of its screens, and leaves the others alone.
        for name in ALL:
            was = {s['screen']: s['name'] for s in stream.sections.values() if s['shown']}
            session.ipc('group', '-a', name)
            session.ipc('query', '-M')
            stream.catch_up()
            names = {s['id']: s['name'] for s in stream.screens.values()}
            shown = {s['screen']: s['name'] for s in stream.sections.values() if s['shown']}
            assert shown == {id: name if name in roles[names[id]][1] else was[id] for id in names}, (name, was, shown)


if os.environ['BUNDLED']:
    sys.exit(77)  # the names of the monitors come from a preload, which needs the shared wlroots
check(LAPTOP, ['role("crt", {identity = "Acme:crt:1", policy = "park"})', 'group("11", {crt = "11"})'], {'11': {}})
check(WORKSTATION, [], {})
