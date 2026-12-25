#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The session object of the event stream: a started chord with its next keys, the lock, the idle stage and
the result of each config load."""
import os
import signal
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

CONFIG = '''config("bindings.chain_timeout_ms", 600000)
bind("super+w;h", "true left", {label = "To the \\"left\\""})
bind("super+w;@l", "true right")
bind("super+w;r;s", "true small")
bind("super+w;r;b", "true big")
bind("super+m:x", "true again")
'''
KEYS = {'escape': 1, 'w': 17, 'r': 19, 's': 31, 'h': 35, 'shift': 42, 'x': 45, 'm': 50}


LABELS = {'true left': 'To the "left"'}  # the others have none


def next_keys(*keys):
    """A command as in `wm --binds`: a string of the config runs in a shell."""
    return [{'key': key, 'command': command and f'/bin/sh -c {command}', 'label': LABELS.get(command)} for key, command in keys]


FIRST = {'keys': ['super+w'], 'next': next_keys(('h', 'true left'), ('@l', 'true right'), ('r', None))}
RESIZE = {'keys': ['super+w', 'r'], 'next': next_keys(('s', 'true small'), ('b', 'true big'))}
TABLE = {'keys': ['super+m'], 'next': next_keys(('x', 'true again'))}
# After each step: the chord. A step is a key, or a command for shale.
CHORDS = [
    ('super+w', FIRST), ('shift', FIRST), ('h', None),
    ('super+w', FIRST), ('r', RESIZE), ('shift', RESIZE), ('s', None),
    ('super+w', FIRST), ('escape', None),
    ('super+w', FIRST), ('x', None),
    ('super+m', TABLE), ('shift', TABLE), ('x', TABLE), ('shift', TABLE), ('escape', None),
    # A bind that goes ends the chord that could still reach it: its memory is gone.
    ('super+w', FIRST), ('wm --unbind super+w;h', None),
    ('super+w', {**FIRST, 'next': FIRST['next'][1:]}), ('wm --bind super+w;@l --label New -- true new', None),
    ('super+w', {**FIRST, 'next': [*next_keys(('r', None)), {'key': '@l', 'command': 'true new', 'label': 'New'}]}), ('config bindings.chain_timeout_ms 1', ...),
    ('shift', None), ('super+w', None),  # the timeout ends it, and Shift starts the time again
]


def press(session, key):
    *modifier, key = key.split('+')
    lines = [f'key {KEYS[key]} 1', f'key {KEYS[key]} 0', 'quit']
    if modifier:
        lines = ['modifiers 64', *lines[:2], 'modifiers 0', 'quit']
    subprocess.run([os.environ['INPUT_DRIVER_BIN']], input='\n'.join(lines) + '\n', text=True, check=True,
                   env=session.env, stdout=subprocess.DEVNULL, timeout=30)


def main():
    with Session(CONFIG) as session:
        init = session.path/'config/shale/init.lua'
        good = init.read_text()
        stream = Stream(session)
        stream.apply()
        session.watch(stream.socket, stream.catch_up)

        def becomes(key, want):
            session.wait(lambda: stream.session[key] == want, lambda: f'{key} to be {want}, not {stream.session[key]}')

        assert stream.session == {'locked': False, 'lock_program': 'none', 'xwayland_hangs': 0, 'idle': None, 'chain': None,
                                  'held_awake': False, 'stay_awake': False, 'keyboard': None,
                                  'lid_closed': False, 'tablet_mode': False, 'on_battery': False, 'config': {'loads': 1, 'errors': [], 'error_count': 0}}, stream.session
        for number, (step, want) in enumerate(CHORDS):
            if step.split('+')[-1] in KEYS:
                press(session, step)
            else:
                session.ipc(*step.split())
            session.ipc('query', '-T')
            stream.catch_up()
            if want is None:
                becomes('chain', None)
            assert want is ... or stream.session['chain'] == want, f'{number}, {step}: {stream.session["chord"]}, not {want}'

        # A lock ends a chord at once. Locked is true later, when each monitor shows the lock.
        session.ipc('config', 'bindings.chain_timeout_ms', '600000')
        press(session, 'super+m')
        history = Stream(session)
        history.apply()
        seen = [(history.session['chain'] is not None, history.session['locked'], history.session['lock_program'])]
        locker = session.client()
        locker('lock')
        session.wait(lambda: locker.take('locked'), 'the lock')
        session.ipc('query', '-T')
        stream.catch_up()
        assert stream.session['locked'] and stream.session['chain'] is None, stream.session
        locker.kill()  # the monitors stay covered
        becomes('lock_program', 'gone')
        locker = session.client()
        locker('lock')
        session.wait(lambda: locker.take('locked'), 'the second lock')
        locker('unlock')
        session.ipc('query', '-T')
        stream.catch_up()
        while history.revision < stream.revision:
            history.apply()
            now = (history.session['chain'] is not None, history.session['locked'], history.session['lock_program'])
            if now != seen[-1]:
                seen.append(now)
        assert seen == [(True, False, 'none'), (False, False, 'running'), (False, True, 'running'), (False, True, 'gone'),
                        (False, True, 'running'), (False, False, 'none')], seen
        # Also one that dies before it covers a monitor: it is no unlock.
        locker = session.client()
        locker('lock')
        locker.kill()
        becomes('lock_program', 'gone')
        locker = session.client()
        locker('lock')
        session.wait(lambda: locker.take('locked'), 'the third lock')
        locker('unlock')
        becomes('lock_program', 'none')

        # The errors: all are counted, the first 32 are sent, and a long one loses its middle.
        init.write_text(good + 'config("no.such.key", 1)\n' * 40 + f'error("{"long " * 400}")\n')
        session.signal(signal.SIGUSR1)
        stream.catch_up()
        config = stream.session['config']
        assert config['loads'] == 2 and len(config['errors']) == 32 and config['error_count'] == 41, config
        assert 'init.lua:' in config['errors'][0] and max(map(len, config['errors'])) < 512, config
        init.write_text(good + 'idle{{timeout_ms = 300, action = "dim"}}\n')
        session.signal(signal.SIGUSR1)
        becomes('config', {'loads': 3, 'errors': [], 'error_count': 0})
        becomes('idle', 'dim')
        press(session, 'x')
        stream.until(lambda windows: stream.session['idle'] is None)  # patch by patch: the stage runs again after 300 ms

        # The monitor sleeps, and stays the primary: a bar does not move to another one.
        init.write_text(good + 'config("idle.power_fade_ms", 0)\nidle{{timeout_ms = 300, action = "off"}}\n')
        session.signal(signal.SIGUSR1)
        session.wait(lambda: not any(m['awake'] for m in session.state().monitors.values()), 'the monitor to be off')
        stream.catch_up()
        assert [s['primary'] for s in stream.monitors.values()] == [True], stream.monitors
        press(session, 'x')
        held(session, stream, init, good)


def held(session, stream, init, good):
    """The command holds the session awake as a window does, also over a reload, and not under a lock."""
    def told():
        session.ipc('query', '-T')
        stream.catch_up()
        return stream.session['held_awake'], stream.session['stay_awake']

    def load(text):
        init.write_text(good + text)
        loads = stream.session['config']['loads']
        session.signal(signal.SIGUSR1)
        session.wait(lambda: stream.session['config']['loads'] == loads + 1, 'the reload')

    load('')
    window = session.client()
    window('open', 'a')
    window('inhibit', 'a')
    session.wait(lambda: told() == (True, False), 'the window to hold it')
    window('close', 'a')
    session.wait(lambda: told() == (False, False), 'the window to let it go')
    for value, want in ('toggle', True), ('on', True), ('toggle', False), ('off', False), ('on', True):
        session.ipc('wm', '--stay-awake', value)
        assert told() == (want, want), (value, stream.session)
    load('idle{{timeout_ms = 1, action = "dim"}}\n')
    time.sleep(0.1)
    assert told() == (True, True) and stream.session['idle'] is None, stream.session
    locker = session.client()
    locker('lock')
    session.wait(lambda: locker.take('locked'), 'the lock')
    session.wait(lambda: told() == (False, True) and stream.session['idle'] == 'dim', 'the idle time to go on under the lock')
    locker('unlock')
    session.wait(lambda: told() == (True, True) and stream.session['idle'] is None, 'the hold after the lock')
    session.ipc('wm', '--stay-awake', 'off')
    session.wait(lambda: told() == (False, False) and stream.session['idle'] == 'dim', 'the idle time after the hold')


main()
