#!/usr/bin/env python3
"""What one step changes in the event stream: exactly these fields of these objects. A `box`, an `area` and a
`node` are left out, because the random walk compares them with the queries."""
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

CONFIG = '''monitor("unknown:unknown:HEADLESS-1", {desktop = {"one", "two"}})
monitor("unknown:unknown:HEADLESS-2", {desktop = {"three"}, scale = 1.25})
'''
# A step is a command for shale or for the client, or a signal. {a} is the node of window a. In a change, the
# screens are left and right, and a window and a section go by their name.
SCRATCH = {'mode': 'scratch', 'section': None, 'screen': None, 'visible': False}
ROWS = [
    ('client open a', {'a': {'app_id': 'a', 'title': '', 'mode': 'tiled', 'fullscreen': False, 'maximized': False,
                             'layer': 'normal', 'flags': [], 'visible': True, 'screen': 'left', 'section': 'one'},
                       'focus': {'window': 'a'}}),
    ('client open b', {'b': {'app_id': 'b', 'title': '', 'mode': 'tiled', 'fullscreen': False, 'maximized': False,
                             'layer': 'normal', 'flags': [], 'visible': True, 'screen': 'left', 'section': 'one'},
                       'focus': {'window': 'b'}}),
    ('node {b} -t floating', {'b': {'mode': 'floating'}}),
    ('node {b} -t fullscreen', {'b': {'fullscreen': True}}),
    ('node {b} -t tiled', {'b': {'mode': 'tiled', 'fullscreen': False}}),
    ('node {b} -t pseudo_tiled', {'b': {'mode': 'pseudo_tiled'}}),
    ('node {b} -l above', {'b': {'layer': 'above'}}),
    ('node {b} -g marked=on', {'b': {'flags': ['marked']}}),
    ('node {b} -g sticky=on', {'b': {'flags': ['sticky', 'marked']}}),
    ('node {b} -g sticky=off', {'b': {'flags': ['marked']}}),
    ('node {b} -g hidden=on', {'b': {'flags': ['hidden', 'marked'], 'visible': False}, 'focus': {'window': 'a'}}),
    ('node {b} -g hidden=off', {'b': {'flags': ['marked'], 'visible': True}}),
    ('node {b} -f', {'focus': {'window': 'b'}}),
    ('scratchpad demote', {'b': SCRATCH, 'focus': {'window': 'a'}}),
    ('desktop two -f', {'a': {'visible': False}, 'focus': {'window': None, 'section': 'two'}}),
    ('desktop one -f', {'a': {'visible': True}, 'focus': {'window': 'a', 'section': 'one'}}),
    ('monitor HEADLESS-2 -n far', {'right': {'name': 'far'}}),
    ('monitor far --primary', {'left': {'primary': False}, 'right': {'primary': True}}),
    ('desktop one -m far', {'a': {'screen': 'right', 'visible': False}, 'focus': {'window': None, 'section': 'two'}}),
    ('group -r dock unknown:unknown:HEADLESS-2', {'right': {'role': 'dock'}}),
    ('group --policy dock park', {}),
    ('signal SIGHUP', {'a': {'screen': None}, 'left': {'primary': True}, 'right': {'connected': False, 'primary': False}}),
    ('client close a', {'a': None}),
]
LEFT_OUT = ('box', 'area', 'node', 'id')


def state(session, stream, sections):
    """The objects of the stream by name, without what the table leaves out."""
    session.query('--windows')  # its answer comes after the patches of the step
    stream.catch_up()
    screens = {s['id']: {'HEADLESS-1': 'left', 'HEADLESS-2': 'right'}[s['connector']] for s in stream.screens.values()}
    objects = {w['app_id']: w for w in stream.windows.values()}
    objects |= {screens[s['id']]: s for s in stream.screens.values()}
    windows = {w['id']: w['app_id'] for w in stream.windows.values()}
    names = {'screen': screens, 'section': sections, 'window': windows}

    def named(value):
        return {key: names[key].get(field) if key in names else field for key, field in value.items()
                if key not in LEFT_OUT}
    return {name: named(value) for name, value in (objects | {'focus': stream.focus}).items()}


def change(was, now):
    """The fields that differ, None for an object that is gone."""
    return {name: None if name not in now else {key: value for key, value in now[name].items()
                                                if was.get(name, {}).get(key, KeyError) != value}
            for name in was | now if was.get(name) != now.get(name)}


def main():
    with Session(CONFIG, WLR_HEADLESS_OUTPUTS='2') as session:
        client = session.client()
        stream = Stream(session)
        stream.apply()
        sections = {}
        for name in ('three', 'two', 'one'):
            session.ipc('desktop', name, '-f')
            state(session, stream, sections)
            sections[stream.focus['section']] = name
        was = state(session, stream, sections)
        for step, want in ROWS:
            nodes = {w['app_id']: w['id'] for w in session.query('--windows')}
            program, *words = step.format(**nodes).split()
            if program == 'client':
                client(*words)
            elif program == 'signal':  # it takes the last screen away
                session.signal(signal.Signals[words[0]])
            else:
                session.ipc(program, *words)
            now = state(session, stream, sections)
            assert change(was, now) == want, f'{step}: {change(was, now)}, not {want}'
            was = now


main()
