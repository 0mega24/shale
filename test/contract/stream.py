#!/usr/bin/env python3
"""What one step changes in the event stream: exactly these fields of these objects. A command goes over the
stream too, and its answer comes when the client has the whole change. A `box`, an `area`, a `node` and an
`identifier` are left out, because the random walk compares them."""
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

CONFIG = '''monitor("unknown:unknown:HEADLESS-1", {desktop = {"one", "two"}})
monitor("unknown:unknown:HEADLESS-2", {desktop = {"three"}, scale = 1.25})
'''
# A step is a command for shale or for the client, or a signal. {a} is the id of window a. In a change, the
# screens are left and right, and a window and a section go by their name. The workspaces do not change here.
OPENS = {'title': '', 'mode': 'tiled', 'fullscreen': False, 'maximized': False, 'layer': 'normal', 'flags': [],
         'visible': True, 'screen': 'left', 'section': 'one'}
SCRATCH = {'mode': 'scratch', 'section': None, 'screen': None, 'visible': False}
ROWS = [
    ('client open a', {'a': {'app_id': 'a', **OPENS}, 'focus': {'window': 'a'}}),
    ('client open b', {'b': {'app_id': 'b', **OPENS}, 'focus': {'window': 'b'}}),
    # A desktop remembers its focused window, also when that starts or stops floating (shale-fmem).
    ('node {b} -t floating', {'b': {'mode': 'floating'}}),
    ('desktop two -f', {'one': {'shown': False}, 'two': {'shown': True}, 'a': {'visible': False}, 'b': {'visible': False},
                        'focus': {'window': None, 'section': 'two'}}),
    ('desktop one -f', {'one': {'shown': True}, 'two': {'shown': False}, 'a': {'visible': True}, 'b': {'visible': True},
                        'focus': {'window': 'b', 'section': 'one'}}),
    ('node {b} -t tiled', {'b': {'mode': 'tiled'}}),
    ('node {a} -t floating', {'a': {'mode': 'floating'}}),
    ('desktop two -f', {'one': {'shown': False}, 'two': {'shown': True}, 'a': {'visible': False}, 'b': {'visible': False},
                        'focus': {'window': None, 'section': 'two'}}),
    ('desktop one -f', {'one': {'shown': True}, 'two': {'shown': False}, 'a': {'visible': True}, 'b': {'visible': True},
                        'focus': {'window': 'b', 'section': 'one'}}),
    ('node {a} -t tiled', {'a': {'mode': 'tiled'}}),
    ('node {b} -t fullscreen', {'b': {'fullscreen': True}}),
    ('node {b} -t pseudo_tiled', {'b': {'mode': 'pseudo_tiled', 'fullscreen': False}}),
    ('node {b} -l above', {'b': {'layer': 'above'}}),
    ('node {b} -g marked=on', {'b': {'flags': ['marked']}}),
    ('node {b} -g sticky=on', {'b': {'flags': ['sticky', 'marked']}}),
    ('node {b} -g sticky=off', {'b': {'flags': ['marked']}}),
    ('node {b} -g hidden=on', {'b': {'flags': ['hidden', 'marked'], 'visible': False}, 'focus': {'window': 'a'}}),
    ('node {b} -g hidden=off', {'b': {'flags': ['marked'], 'visible': True}}),
    ('node {b} -f', {'focus': {'window': 'b'}}),
    ('scratchpad demote', {'b': SCRATCH, 'focus': {'window': 'a'}}),
    ('desktop one -l monocle', {'one': {'layout': 'monocle'}}),
    ('monitor HEADLESS-2 -n far', {'right': {'name': 'far'}}),
    # The left one is the primary when the config names none.
    ('monitor HEADLESS-1 --pos 0,0', {}),
    ('monitor far --pos -1280,0', {'left': {'primary': False}, 'right': {'primary': True}}),
    ('monitor far --pos 1280,0', {'left': {'primary': True}, 'right': {'primary': False}}),
    ('monitor far --primary', {'left': {'primary': False}, 'right': {'primary': True}}),
    ('desktop one -m far', {'one': {'screen': 'right', 'order': 1, 'shown': False}, 'two': {'order': 0, 'shown': True},
                            'a': {'screen': 'right', 'visible': False}, 'focus': {'window': None, 'section': 'two'}}),
    ('desktop three -f', {'focus': {'screen': 'right', 'section': 'three'}}),
    ('desktop two -f', {'focus': {'screen': 'left', 'section': 'two'}}),
    ('group -r dock unknown:unknown:HEADLESS-2', {'right': {'role': 'dock'}}),
    ('group --policy dock park', {}),
    ('signal SIGHUP', {'left': {'primary': True}, 'right': {'connected': False, 'primary': False},
                       'one': {'screen': None}, 'three': {'screen': None, 'shown': False}, 'a': {'screen': None}}),
    # No screen shows a window that goes to a parked one (shale-abk6.9).
    ('client open c', {'c': {'app_id': 'c', **OPENS, 'section': 'two'}, 'focus': {'window': 'c'}}),
    ('node {c} -m far', {'c': {'section': 'three', 'screen': None, 'visible': False}, 'focus': {'window': None}}),
    ('client open d', {'d': {'app_id': 'd', **OPENS, 'section': 'two'}, 'focus': {'window': 'd'}}),
    ('node {d} -t floating', {'d': {'mode': 'floating'}}),
    ('node {d} -m far', {'d': {'section': 'three', 'screen': None, 'visible': False}, 'focus': {'window': None}}),
    ('client close a', {'a': None}),
]
LEFT_OUT = ('box', 'area', 'node', 'id', 'identifier')


def state(stream):
    """The objects of the stream by name, without what the table leaves out."""
    screens = {s['id']: {'HEADLESS-1': 'left', 'HEADLESS-2': 'right'}[s['connector']] for s in stream.screens.values()}
    sections = {s['id']: s['name'] for s in stream.sections.values()}
    objects = {w['app_id']: w for w in stream.windows.values()}
    objects |= {s['name']: s for s in stream.sections.values()}
    objects |= {f"workspace {w['name']}": w for w in stream.workspaces.values()}
    objects |= {screens[s['id']]: s for s in stream.screens.values()}
    windows = {w['id']: w['app_id'] for w in stream.windows.values()}
    workspaces = {w['id']: w['name'] for w in stream.workspaces.values()}
    names = {'screen': screens, 'workspace': workspaces, 'section': sections, 'window': windows}

    def named(value):
        return {key: names[key].get(field) if key in names else field for key, field in value.items()
                if key not in LEFT_OUT}
    return {name: named(value) for name, value in (objects | {'focus': stream.focus, 'session': stream.session}).items()}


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
        was = state(stream)
        for step, want in ROWS:
            ids = {w['app_id']: w['id'] for w in stream.windows.values()}
            program, *words = step.format(**ids).split()
            if program not in ('client', 'signal'):
                done = stream.do(program, *words)
                assert done['ok'], (step, done)
            else:
                if program == 'client':
                    client(*words)
                else:  # it takes the last screen away
                    session.signal(signal.Signals[words[0]])
                session.query('--windows')  # its answer comes after the patches of the step
                stream.catch_up()
            now = state(stream)
            assert change(was, now) == want, f'{step}: {change(was, now)}, not {want}'
            was = now


main()
