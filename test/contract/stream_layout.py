#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The owner's two machines in the event stream: which subspace each workspace has on each monitor. The configs
have the workspaces of the real ones, and made-up monitors."""
import os
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

ALL = '1234567890'
# For each monitor: whether its workspaces wait for it (park) or go to the first one, and their names in order.
LAPTOP = {'laptop': ('park', ALL), 'primary': ('collapse', ALL), 'secondary': ('collapse', ALL)}
WORKSTATION = {'primary': ('park', '123450'), 'secondary': ('collapse', '4560'),
               'reference': ('collapse', '457890')}


def config(monitors, more):
    lines = [f'monitor("Acme:{monitor}:1", {{name = "{monitor}"}})' for monitor in monitors]
    first = next(iter(monitors))
    for name in ALL:
        lists = [f'{{"{monitor}"}}' if policy == 'park' else f'{{"{monitor}", "{first}"}}'
                 for monitor, (policy, names) in monitors.items() if name in names]
        lines.append(f'workspace("{name}", {", ".join(lists)})')
    return '\n'.join(lines + more) + '\n'


def layout(stream):
    """The subspaces of each workspace: the name of each one, by monitor. And the order on each monitor."""
    monitors = {s['id']: s['name'] for s in stream.monitors.values()}
    workspaces = {w['name']: {} for w in stream.workspaces.values()}
    assert len(workspaces) == len(stream.workspaces), 'two workspaces with one name'
    order = {}
    for s in sorted(stream.subspaces.values(), key=lambda s: s['order']):
        if s['monitor'] is None:
            continue
        workspaces[stream.workspaces[str(s['workspace'])]['name']][monitors[s['monitor']]] = s['name']
        order.setdefault(monitors[s['monitor']], []).append(s['name'])
    return workspaces, {monitor: ''.join(names) for monitor, names in order.items()}


def check(monitors_of, more=(), waits=()):
    """waits: the workspaces of a monitor that is not there."""
    edid = Path(os.environ['TMPDIR'], 'edid')
    first, *others = monitors_of
    edid.write_text(f'DP-1 Acme {first} 1')
    with Session(config(monitors_of, list(more)), FAKE_EDID=str(edid), LD_PRELOAD=os.environ['FAKE_EDID_SO'],
                 WLR_HEADLESS_OUTPUTS='1') as session:
        for number, monitor in enumerate(others, 2):
            edid.write_text(f'DP-{number} Acme {monitor} 1')
            session.signal(signal.SIGUSR2)
        stream = Stream(session)
        stream.apply()
        workspaces, order = layout(stream)
        want = {name: {monitor: name for monitor, (_, names) in monitors_of.items() if name in names} for name in ALL}
        want |= {name: {} for name in waits}
        assert workspaces == want, f'{workspaces}, not {want}'
        assert order == {monitor: names for monitor, (_, names) in monitors_of.items()}, order
        # One key shows a workspace on each of its monitors, and leaves the others alone.
        for name in ALL:
            was = {s['monitor']: s['name'] for s in stream.subspaces.values() if s['shown']}
            session.ipc('workspace', '-a', name)
            session.ipc('query', '-T')
            stream.catch_up()
            names = {s['id']: s['name'] for s in stream.monitors.values()}
            shown = {s['monitor']: s['name'] for s in stream.subspaces.values() if s['shown']}
            assert shown == {id: name if name in monitors_of[names[id]][1] else was[id] for id in names}, (name, was, shown)


if os.environ['BUNDLED']:
    sys.exit(77)  # the names of the monitors come from a preload, which needs the shared wlroots
check(LAPTOP, ['monitor("Acme:crt:1", {name = "crt"})', 'workspace("11", {"crt"})'], ['11'])
check(WORKSTATION)
