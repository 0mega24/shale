#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""What one step changes in the event stream: exactly these fields of these objects. A command goes over the
stream too, and its answer comes when the client has the whole change. A `stack`, a `node` and an `identifier` are left
out, because the random walk compares them, and a `pid` (swallow_plugin.py). So are the boxes in ROWS, not in the other tables."""
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

CONFIG = '''workspace("one", {"HEADLESS-1"}) workspace("two", {"HEADLESS-1"}) workspace("three", {"HEADLESS-2"})
monitor("unknown:unknown:HEADLESS-2", {scale = 1.25})
'''
# A step is a command for shale or for the client, or a signal. {a} is the id of window a. In a change, the
# monitors are left and right, and a window and a subspace go by their name. The workspaces do not change here.
OPENS = {'title': '', 'state': 'tiled', 'fullscreen': False, 'maximized': False, 'level': 'normal', 'flags': [],
         'private': False, 'recording': False, 'keyboard_grabbed': False, 'keeps_awake': False, 'monitor_focused': False,
         'unresponsive': False, 'parent': None, 'visible': True, 'monitor': 'left', 'subspace': 'one', 'instance': '',
         'scratchpad': None, 'scratchpad_monitor': None, 'overrides': {}}
SCRATCH = {'state': 'scratchpad', 'subspace': None, 'monitor': None, 'visible': False, 'scratchpad': 'b'}
ROWS = [
    ('client open a', {'a': {'app_id': 'a', **OPENS}, 'focus': {'window': 'a'}}),
    # A rule makes a window private at once, and a title in the same patch. Here no other window can
    # change on its own between the two.
    ('rule -a a private=hide', {'a': {'private': True}}),
    ('rule -r all', {'a': {'private': False}}),
    ('node {a} --override opacity=0.5', {'a': {'overrides': {'opacity': '0.5'}}}),
    ('node {a} --override private=hide', {'a': {'overrides': {'opacity': '0.5', 'private': 'hide'}, 'private': True}}),
    ('node {a} --clear-override', {'a': {'overrides': {}, 'private': False}}),
    ('rule -a *:*:secret* private=hide', {}),
    ('client title a secret', {'a': {'title': 'secret', 'private': True}}),
    ('client title a plain', {'a': {'title': 'plain', 'private': False}}),
    ('client open b', {'b': {'app_id': 'b', **OPENS}, 'focus': {'window': 'b'}}),
    # A subspace remembers its focused window, also when that starts or stops floating.
    ('node {b} -t floating', {'b': {'state': 'floating'}}),
    ('subspace two -f', {'one': {'shown': False}, 'two': {'shown': True}, 'a': {'visible': False}, 'b': {'visible': False},
                        'focus': {'window': None, 'subspace': 'two'}}),
    ('subspace one -f', {'one': {'shown': True}, 'two': {'shown': False}, 'a': {'visible': True}, 'b': {'visible': True},
                        'focus': {'window': 'b', 'subspace': 'one'}}),
    ('node {b} -t tiled', {'b': {'state': 'tiled'}}),
    ('node {a} -t floating', {'a': {'state': 'floating'}}),
    ('subspace two -f', {'one': {'shown': False}, 'two': {'shown': True}, 'a': {'visible': False}, 'b': {'visible': False},
                        'focus': {'window': None, 'subspace': 'two'}}),
    ('subspace one -f', {'one': {'shown': True}, 'two': {'shown': False}, 'a': {'visible': True}, 'b': {'visible': True},
                        'focus': {'window': 'b', 'subspace': 'one'}}),
    ('node {a} -t tiled', {'a': {'state': 'tiled'}}),
    ('node {b} -t fullscreen', {'b': {'fullscreen': True}}),
    ('node {b} -t pseudo_tiled', {'b': {'state': 'pseudo_tiled', 'fullscreen': False}}),
    ('node {b} -l above', {'b': {'level': 'above'}}),
    ('node {b} -g marked=on', {'b': {'flags': ['marked']}}),
    # A sticky window floats, and comes along to each subspace of its monitor. It has the focus there
    # while no other window can.
    ('node {b} -g sticky=on', {'b': {'state': 'floating', 'flags': ['sticky', 'marked']}}),
    ('subspace two -f', {'one': {'shown': False}, 'two': {'shown': True}, 'a': {'visible': False}, 'b': {'subspace': 'two'},
                        'focus': {'subspace': 'two'}}),
    # It stays, belongs to this subspace, and is in front of all the others.
    ('node {b} -t fullscreen', {'b': {'fullscreen': True}}),
    ('subspace one -f', {'one': {'shown': True}, 'two': {'shown': False}, 'a': {'visible': True}, 'b': {'visible': False},
                        'focus': {'window': 'a', 'subspace': 'one'}}),
    ('node {b} -t floating', {'b': {'fullscreen': False, 'visible': True, 'subspace': 'one'}}),
    ('subspace two -f', {'one': {'shown': False}, 'two': {'shown': True}, 'a': {'visible': False}, 'b': {'subspace': 'two'},
                        'focus': {'window': 'b', 'subspace': 'two'}}),
    ('node {b} -g sticky=off', {'b': {'flags': ['marked']}}),
    ('subspace one -f', {'one': {'shown': True}, 'two': {'shown': False}, 'a': {'visible': True}, 'b': {'visible': False},
                        'focus': {'window': 'a', 'subspace': 'one'}}),
    ('node {b} -g sticky=on', {'b': {'flags': ['sticky', 'marked'], 'visible': True, 'subspace': 'one'}}),
    ('subspace three -f', {'a': {'monitor_focused': True}, 'focus': {'window': None, 'monitor': 'right', 'subspace': 'three'}}),  # not on another monitor
    ('subspace one -f', {'a': {'monitor_focused': False}, 'focus': {'window': 'a', 'monitor': 'left', 'subspace': 'one'}}),
    ('node {b} -t tiled', {'b': {'state': 'tiled', 'flags': ['marked']}}),
    ('node {b} -t fullscreen', {'b': {'fullscreen': True}, 'focus': {'window': 'b'}}),
    ('node {b} -g sticky=on', {'b': {'state': 'floating', 'flags': ['sticky', 'marked']}}),
    ('node {b} -t tiled', {'b': {'state': 'tiled', 'fullscreen': False, 'flags': ['marked']}}),
    ('node {a} -f', {'focus': {'window': 'a'}}),
    ('node {b} -f', {'focus': {'window': 'b'}}),
    ('node {b} -g minimized=on', {'b': {'flags': ['minimized', 'marked'], 'visible': False}, 'focus': {'window': 'a'}}),
    ('node {b} -g minimized=off', {'b': {'flags': ['marked'], 'visible': True}}),
    ('node {b} -f', {'focus': {'window': 'b'}}),
    ('scratchpad move', {'b': SCRATCH, 'focus': {'window': 'a'}}),
    ('subspace one -l monocle', {'one': {'layout': 'monocle'}}),
    ('subspace one -l next', {'one': {'layout': 'tree'}}),
    ('subspace one -l prev', {'one': {'layout': 'monocle'}}),
    ('monitor HEADLESS-2 -n far', {'right': {'name': 'far'}}),
    ('config zoom.max 4', {}),
    ('monitor far --zoom 2.5', {'left': {'zoom': 2.5}, 'right': {'zoom': 2.5}}),
    ('monitor far --zoom +', {'left': {'zoom': 3.0}, 'right': {'zoom': 3.0}}),
    ('config zoom.duration_ms 300', {}),  # one change for the whole move
    ('monitor far --zoom 4', {'left': {'zoom': 4.0}, 'right': {'zoom': 4.0}}),
    ('config zoom.max 1', {'left': {'zoom': 1.0}, 'right': {'zoom': 1.0}}),
    # The left one is the primary when the config names none.
    ('monitor HEADLESS-1 --position 0,0', {}),
    ('monitor far --position -1280,0', {'left': {'primary': False}, 'right': {'primary': True}}),
    ('monitor far --position 1280,0', {'left': {'primary': True}, 'right': {'primary': False}}),
    ('monitor far --primary', {'left': {'primary': False}, 'right': {'primary': True}}),
    ('subspace three -f', {'a': {'monitor_focused': True}, 'focus': {'window': None, 'monitor': 'right', 'subspace': 'three'}}),
    ('subspace two -f', {'one': {'shown': False}, 'two': {'shown': True}, 'a': {'visible': False, 'monitor_focused': False},
                        'focus': {'monitor': 'left', 'subspace': 'two'}}),
    ('signal SIGHUP', {'left': {'primary': True}, 'right': {'in_use': False, 'awake': False, 'primary': False},
                       'three': {'monitor': None, 'shown': False}}),
    # No monitor shows a window that goes to a parked one.
    ('client open c', {'c': {'app_id': 'c', **OPENS, 'subspace': 'two'}, 'focus': {'window': 'c'}}),
    ('node {c} -m far', {'c': {'subspace': 'three', 'monitor': None, 'visible': False}, 'focus': {'window': None}}),
    ('client open d', {'d': {'app_id': 'd', **OPENS, 'subspace': 'two'}, 'focus': {'window': 'd'}}),
    ('node {d} -t floating', {'d': {'state': 'floating'}}),
    ('node {d} -m far', {'d': {'subspace': 'three', 'monitor': None, 'visible': False}, 'focus': {'window': None}}),
    ('rule -a e private=hide', {}),
    ('client open e', {'e': {'app_id': 'e', **OPENS, 'subspace': 'two', 'private': True}, 'focus': {'window': 'e'}}),
    ('client close a', {'a': None}),
    ('scratchpad toggle', {'b': {'visible': True, 'scratchpad_monitor': 'left'}, 'focus': {'window': 'b'}}),
    # No monitor is there, so no window is visible.
    ('signal SIGHUP', {'left': {'in_use': False, 'awake': False, 'primary': False}, 'one': {'monitor': None},
                       'two': {'monitor': None, 'shown': False}, 'b': {'visible': False, 'scratchpad_monitor': None},
                       'e': {'monitor': None, 'visible': False}, 'focus': {'window': None, 'monitor': None, 'subspace': None}}),
    ('signal SIGUSR2', {'left': {'in_use': True, 'awake': True, 'primary': True}, 'one': {'monitor': 'left'},
                        'two': {'monitor': 'left', 'shown': True}, 'b': {'visible': True, 'scratchpad_monitor': 'left'},
                        'e': {'monitor': 'left', 'visible': True}, 'focus': {'window': 'b', 'monitor': 'left', 'subspace': 'two'}}),
    ('client open f', {'f': {'app_id': 'f', **OPENS, 'subspace': 'two'}, 'b': {'visible': False, 'scratchpad_monitor': None}, 'focus': {'window': 'f'}}),
    ('client open g dialog f', {'g': {'app_id': 'g', **OPENS, 'state': 'floating', 'subspace': 'two', 'parent': 'f'}, 'focus': {'window': 'g'}}),
    ('client open h dialog g', {'h': {'app_id': 'h', **OPENS, 'state': 'floating', 'subspace': 'two', 'parent': 'g'}, 'focus': {'window': 'h'}}),
    ('client close g', {'g': None, 'h': {'parent': 'f'}}),
    ('client close f', {'f': None, 'h': {'parent': None}}),
    ('client open i', {'i': {'app_id': 'i', **OPENS, 'subspace': 'two'}, 'focus': {'window': 'i'}}),
    ('client parent h i', {'h': {'parent': 'i'}}),
    ('client inhibit i', {'i': {'keeps_awake': True}, 'session': {'held_awake': True}}),
    ('client shortcuts i', {'i': {'keyboard_grabbed': True}}),
    ('node {h} -f', {'i': {'keyboard_grabbed': False}, 'focus': {'window': 'h'}}),
    ('node {i} -f', {'i': {'keyboard_grabbed': True}, 'focus': {'window': 'i'}}),
    ('client shortcuts i off', {'i': {'keyboard_grabbed': False}}),
    ('client unmap i', {'i': None, 'h': {'parent': None}, 'focus': {'window': 'h'}, 'session': {'held_awake': False}}),
]
# The windows of the left monitor after a step, the front one first.
STACKS = [
    ('client open a', 'a'), ('client open b', 'b a'), ('client open c', 'c b a'),
    ('node {a} -t floating', 'a c b'), ('node {b} -t floating', 'b a c'), ('node {c} -f', 'b a c'),
    ('node {a} -f', 'a b c'), ('node {b} -l above', 'b a c'), ('node {b} -l normal', 'a b c'),
    ('node {c} -t fullscreen', 'c a b'), ('node {c} -t tiled', 'a b c'), ('node {b} -g minimized=on', 'a c'),
    ('node {b} -g minimized=off', 'a b c'), ('node {c} -f', 'a b c'), ('scratchpad move', 'a b'),
    ('scratchpad toggle', 'c a b'), ('scratchpad toggle', 'a b'), ('subspace two -f', ''), ('subspace one -f', 'a b'),
]
# The windows of both monitors after a step: a is of the left one and hangs over b on the right one. The stack of each
# monitor stays the same, so only this one tells which of the two a click finds. The order can change alone.
OVERHANG = [
    ('client open a', 'a'), ('node {a} -t floating', 'a'), ('node {a} -v 600 0', 'a'), ('client open b', 'a b'),
    ('node {b} -w three', 'a b'), ('node {b} -t floating', 'b a'), ('node {a} -f', 'a b'), ('node {b} -f', 'b a'),
    ('node {a} -f', 'a b'), ('node {b} -l above', 'b a'), ('node {b} -l normal', 'a b'), ('subspace two -f', 'b'),
    ('subspace one -f', 'a b'),
]
LEFT_OUT = ('stack', 'node', 'id', 'group', 'identifier', 'pid')


def box(x, y, width, height):
    return {'x': x, 'y': y, 'width': width, 'height': height}


def place(*whole, area=None, **more):
    return {'box': box(*whole), 'area': box(*(area or whole)), 'window_area': box(*(area or whole)), **more}


def mode(width, height, rate=None):
    return {'mode': {'width': width, 'height': height, 'refresh_rate': rate}}


def loads(count):
    return {'session': {'config': {'loads': count, 'errors': [], 'error_count': 0}}}


# The next two tables have the boxes too, and each step with a change is one patch, any other one none.
FILES = {'scaled': '''monitor("unknown:unknown:HEADLESS-1", {position = {0, 0}, scale = 2})
config_for("unknown:unknown:HEADLESS-1", "underscan.left", 20)''',
         'more': f'{CONFIG}config("border_width", 0) workspace("four", {{"HEADLESS-1"}})'}
SECOND = {'identity': 'unknown:unknown:HEADLESS-2', 'connector': 'HEADLESS-2', 'name': 'HEADLESS-2',
          'in_use': True, 'mirror_of': None, 'awake': True, 'primary': False, 'scale': 1.0, 'transform': 'normal', 'zoom': 1.0,
          'vrr': {'supported': False, 'setting': 'off', 'active': False}, **mode(1280, 720)}
MONITORS = [  # one monitor, no window
    ('monitor HEADLESS-1 --mode 640x480', {'left': place(0, 0, 640, 480, **mode(640, 480))}),
    ('monitor HEADLESS-1 --mode 640x480', {}),
    ('monitor HEADLESS-1 --scale 2 --transform 90', {'left': place(0, 0, 240, 320, scale=2.0, transform='90')}),
    ('monitor HEADLESS-1 --mode 1280x960 --scale 4', {'left': {'scale': 4.0, **mode(1280, 960)}}),  # it is as large as before
    ('monitor HEADLESS-1 --mode 1280x720 --scale 1 --transform normal',
     {'left': place(0, 0, 1280, 720, scale=1.0, transform='normal', **mode(1280, 720))}),
    ('monitor HEADLESS-1 --mode 1280x720@59.951', {'left': mode(1280, 720, 59.951)}),
    ('monitor HEADLESS-1 --mode 1280x720', {'left': mode(1280, 720)}),
    ('config underscan.top 17', {'left': {'area': box(0, 17, 1280, 703), 'window_area': box(0, 17, 1280, 703)}}),
    ('config underscan.top 17', {}),
    ('config border_width 5', {}),
    ('config underscan.top 0', {'left': {'area': box(0, 0, 1280, 720), 'window_area': box(0, 0, 1280, 720)}}),
    # The automatic place of a new monitor follows the one on its left.
    ('signal SIGUSR2', {'right': place(1280, 0, 1280, 720, **SECOND)}),
    ('monitor HEADLESS-1 --mode 640x480', {'left': place(0, 0, 640, 480, **mode(640, 480)), 'right': place(640, 0, 1280, 720)}),
    ('reload scaled', {'left': place(0, 0, 320, 240, area=(20, 0, 300, 240), scale=2.0), 'right': place(320, 0, 1280, 720),
                       **loads(2)}),
    ('reload scaled', loads(3)),
    ('monitor HEADLESS-2 --position 320,100', {'right': place(320, 100, 1280, 720)}),
    # No workspace waits for it, so it leaves.
    ('signal SIGHUP', {'right': None}),
    ('signal SIGUSR2', {'right': place(320, 0, 1280, 720, **SECOND)}),
    ('client layer bar top 30', {'left': {'window_area': box(20, 30, 300, 210)}}),
    ('client close bar', {'left': {'window_area': box(20, 0, 300, 240)}}),
]
# What a command does to a window that the focus is not on: b, on a hidden workspace and on the other monitor.
SHOW_ONE = {'one': {'shown': True}, 'two': {'shown': False}, 'a': {'visible': True}, 'b': {'visible': False},
            'focus': {'window': 'a', 'subspace': 'one'}}
SHOW_TWO = {'one': {'shown': False}, 'two': {'shown': True}, 'a': {'visible': False}, 'b': {'visible': True},
            'focus': {'window': 'b', 'subspace': 'two'}}
AWAY = [  # no border: the client draws its width in steps of 8, and a floating window takes that
    ('client open a', {'a': {'app_id': 'a', **OPENS, 'box': box(0, 0, 1280, 720)}, 'focus': {'window': 'a'}}),
    ('client open b', {'b': {'app_id': 'b', **OPENS, 'box': box(640, 0, 640, 720)}, 'a': {'box': box(0, 0, 640, 720)},
                       'focus': {'window': 'b'}}),
    ('node {b} -t floating', {'b': {'state': 'floating', 'box': box(320, 144, 640, 432)}, 'a': {'box': box(0, 0, 1280, 720)}}),
    ('node {b} -w two', {'b': {'subspace': 'two', 'visible': False}, 'focus': {'window': 'a'}}),
    ('node {b} -f', SHOW_TWO),
    ('node {b} -t tiled', {'b': {'state': 'tiled', 'box': box(0, 0, 1280, 720)}}),
    ('subspace one -f', SHOW_ONE),
    ('node {b} -f', SHOW_TWO),
    ('subspace one -f', SHOW_ONE),
    ('node {b} -g marked=on', {'b': {'flags': ['marked']}}),
    ('node {b} -g marked=off', {'b': {'flags': []}}),
    ('node {b} -t floating', {'b': {'state': 'floating', 'box': box(320, 144, 640, 432)}}),
    ('node {b} -v 5 5', {'b': {'box': box(325, 149, 640, 432)}}),
    ('node {b} -z right 16 0', {'b': {'box': box(325, 149, 656, 432)}}),
    ('node {b} -t tiled', {'b': {'state': 'tiled', 'box': box(0, 0, 1280, 720)}}),  # no monitor shows it
    ('node {b} -w three', {'b': {'subspace': 'three', 'monitor': 'right', 'visible': True, 'monitor_focused': True, 'box': box(1280, 0, 1024, 576)}}),
    ('node {b} -g marked=on', {'b': {'flags': ['marked']}}),
    ('node {b} -g marked=off', {'b': {'flags': []}}),
    ('node {b} -t floating', {'b': {'state': 'floating', 'box': box(1474, 76, 656, 432)}}),  # as on the other monitor
    ('node {b} -v 5 5', {'b': {'box': box(1479, 81, 656, 432)}}),
    ('node {b} -z right 16 0', {'b': {'box': box(1479, 81, 672, 432)}}),
    ('client close b', {'b': None}),
    ('reload more', {'four': {'name': 'four', 'workspace': 'four', 'monitor': 'left', 'order': 2, 'layout': 'tree',
                              'shown': False}, 'workspace four': {'name': 'four', 'order': 3}, **loads(2)}),
    ('reload more', loads(3)),
]

# A tab with its window: the row of a workspace that no monitor shows has none.
TABS = [
    ('client open a', {'a': {'app_id': 'a', **OPENS, 'box': box(0, 0, 1280, 720)}, 'focus': {'window': 'a'}}),
    ('client open b', {'a': {'box': box(0, 0, 640, 720)}, 'b': {'app_id': 'b', **OPENS, 'box': box(640, 0, 640, 720)}, 'focus': {'window': 'b'}}),
    ('node {b} --tab {a}', {'a': {'box': box(0, 20, 1280, 700), 'visible': False}, 'b': {'box': box(0, 20, 1280, 700)},
                            'tab a': {'order': 0, 'box': box(0, 0, 639, 20), 'shown': False},
                            'tab b': {'order': 1, 'box': box(640, 0, 640, 20), 'shown': True}}),
    ('node --tab-order 0', {'tab a': {'order': 1, 'box': box(640, 0, 640, 20)}, 'tab b': {'order': 0, 'box': box(0, 0, 639, 20)}}),
    ('config tabs.drawn_by shell', {}),
    ('config tabs.height 0', {'a': {'box': box(0, 0, 1280, 720)}, 'b': {'box': box(0, 0, 1280, 720)}, 'tab a': {'box': box(0, 0, 0, 0)}, 'tab b': {'box': box(0, 0, 0, 0)}}),
    ('subspace two -f', {'one': {'shown': False}, 'two': {'shown': True}, 'b': {'visible': False}, 'tab a': None, 'tab b': None,
                         'focus': {'window': None, 'subspace': 'two'}}),
]


def state(stream, boxes):
    """The objects of the stream by name, without what the table leaves out."""
    monitors = {s['id']: {'HEADLESS-1': 'left', 'HEADLESS-2': 'right'}[s['connector']] for s in stream.monitors.values()}
    subspaces = {s['id']: s['name'] for s in stream.subspaces.values()}
    objects = {w['app_id']: w for w in stream.windows.values()}
    objects |= {s['name']: s for s in stream.subspaces.values()}
    objects |= {f"workspace {w['name']}": w for w in stream.workspaces.values()}
    objects |= {monitors[s['id']]: s for s in stream.monitors.values()}
    windows = {w['id']: w['app_id'] for w in stream.windows.values()}
    workspaces = {w['id']: w['name'] for w in stream.workspaces.values()}
    objects |= {f"tab {windows[t['id']]}": t for t in stream.tabs.values()}
    names = {'monitor': monitors, 'scratchpad_monitor': monitors, 'workspace': workspaces, 'subspace': subspaces, 'window': windows, 'parent': windows}

    def named(value):
        return {key: names[key].get(field) if key in names else field for key, field in value.items()
                if key not in LEFT_OUT and (boxes or key not in ('box', 'area', 'window_area'))}
    return {name: named(value) for name, value in (objects | {'focus': stream.focus, 'session': stream.session}).items()}


def change(was, now):
    """The fields that differ, None for an object that is gone."""
    return {name: None if name not in now else {key: value for key, value in now[name].items()
                                                if was.get(name, {}).get(key, KeyError) != value}
            for name in was | now if was.get(name) != now.get(name)}


def check_stacks(session, stream, client, rows, stack):
    for step, want in rows:
        focus, stream.sent = stream.focus, []
        program, *words = step.format(**{w['app_id']: w['id'] for w in stream.windows.values()}).split()
        if program == 'client':
            client(*words)
            session.state().listed()
            stream.catch_up()
        else:
            assert (done := stream.do(program, *words))['ok'], (step, done)
        names = ' '.join(stream.windows[str(id)]['app_id'] for id in stack(stream))
        assert names == want, f'{step}: {names}, not {want}'
        assert ('focus' in stream.sent) == (stream.focus != focus), f'{step}: the focus came, and is as before: {focus}'


def check(session, rows, boxes=False):
    client = session.client()
    stream = Stream(session)
    stream.apply()
    was, revision = state(stream, boxes), stream.revision
    for step, want in rows:
        ids = {w['app_id']: w['id'] for w in stream.windows.values()}
        program, *words = step.format(**ids).split()
        if program not in ('client', 'signal', 'reload'):
            done = stream.do(program, *words)
            assert done['ok'], (step, done)
        else:
            if program == 'client':
                client(*words)
            elif program == 'signal':  # SIGHUP takes the last monitor away, SIGUSR2 brings one
                session.signal(signal.Signals[words[0]])
            else:
                (session.path/'config/shale/init.lua').write_text(FILES[words[0]])
                session.signal(signal.SIGUSR1)
            session.state().listed()  # its answer comes after the patches of the step
            stream.catch_up()
        now = state(stream, boxes)
        assert change(was, now) == want, f'{step}: {change(was, now)}, not {want}'
        if boxes or 'title' in words:
            assert stream.revision == revision + bool(want), f'{step}: {stream.revision - revision} patches'
        was, revision = now, stream.revision


def main():
    # Also while a window moves or fades: one that hides leaves the stack at the start of its fade.
    def left(stream):
        return next(s for s in stream.monitors.values() if s['connector'] == 'HEADLESS-1')['stack']
    for profile, rows, stack in (('none', STACKS, left), ('default', STACKS, left), ('none', OVERHANG, lambda stream: stream.stack['windows'])):
        with Session(f'{CONFIG}config("animation.profile", "{profile}")\n', WLR_HEADLESS_OUTPUTS='2') as session:
            stream = Stream(session)
            stream.apply()
            check_stacks(session, stream, session.client(), rows, stack)
    for config, monitors, rows in ((CONFIG, '2', ROWS), ('', '1', MONITORS), (f'{CONFIG}config("border_width", 0)\n', '2', AWAY),
                                   (f'{CONFIG}config{{border_width = 0, outer_gap = 0, inner_gap = 0, ["tabs.enabled"] = true, ["tabs.height"] = 20}}\n', '1', TABS)):
        with Session(config, WLR_HEADLESS_OUTPUTS=monitors) as session:
            check(session, rows, boxes=rows is not ROWS)


main()
