#!/usr/bin/env python3
"""A reload applies only what changed in init.lua. Each row brings the session into a state, saves the file (as it
is, and with another line changed), and the state is still there. Then what the file does change applies."""
import json
import os
import signal
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

SCREEN = 'unknown:unknown:HEADLESS-1'
LINES = {
    'other': 'config("scratchpad.spawn_command", "one")',
    'timeout': 'config("bindings.chain_timeout_ms", 600000)',
    'border': 'config("border_width", 3)',
    'scoped': f'config_for("{SCREEN}", "window_gap", 4)',
    'screen': f'monitor("{SCREEN}", {{scale = 1.5, name = "desk"}})',
    'role': f'role("main", {{identity = "{SCREEN}"}})',
    'chain': 'bind("super+w;h", "true")',
    'table': 'bind("super+m:x", "true")',
    'taken': 'bind("super+t", "true")',
    'gone': 'bind("super+g", "true")',
    'rule': 'rule("calm-rule", {state = "floating", opacity = 0.5})',
    'idle': 'idle({{timeout_ms = 200, action = "dim"}})',
}
KEYS = {'escape': 1, 'w': 17, 'r': 19, 'x': 45, 'm': 50}
SUPER = 64


def main():
    with Session('\n'.join(LINES.values())) as session:
        # Each run of the command of super+r writes one byte here.
        fifo = session.path/'fired'
        os.mkfifo(fifo)
        pipe = os.open(fifo, os.O_RDWR | os.O_NONBLOCK)
        fired = bytearray()
        session.watch(pipe, lambda: fired.extend(os.read(pipe, 1 << 16)))
        lines = {**LINES, 'repeat': f'bind("super+r", "printf . >{fifo}", {{repeat_delay_ms = 30, repeat_interval_ms = 30}})'}

        stream = Stream(session)
        stream.apply()
        session.watch(stream.socket, stream.catch_up)
        driver = subprocess.Popen([os.environ['INPUT_DRIVER_BIN']], env=session.env, stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True)
        assert driver.stdout.readline() == 'ready\n'

        def send(*commands):
            for command in commands:
                print(command, file=driver.stdin, flush=True)
                assert driver.stdout.readline() == f'done {command}\n'

        def tap(key, modifiers=0):
            send(f'modifiers {modifiers}', f'key {KEYS[key]} 1', f'key {KEYS[key]} 0', 'modifiers 0')

        def save(**changed):
            """Saves init.lua with these lines changed (None drops one) and reloads. Gives the patches of it."""
            lines.update(changed)
            init = session.path/'config/shale/init.lua'
            init.write_text('config("animation.profile", "none")\n' + '\n'.join(filter(None, lines.values())))
            session.ipc('query', '-M')
            stream.catch_up()
            start = Stream(session)
            start.apply()
            session.signal(signal.SIGUSR1)
            stream.catch_up()
            patches = []
            while start.revision < stream.revision:
                patches.append(start.apply())
            start.close()
            assert stream.session['config']['errors'] == [], stream.session['config']
            return patches

        def screen():
            return next(iter(stream.screens.values()))

        def keys():
            return stream.session['chord'] and stream.session['chord']['keys']

        def fires():
            session.poll()
            count = len(fired)
            session.wait(lambda: len(fired) > count + 2, 'the held key to repeat')
            return True

        def binds():
            return {bind['keys']: bind['command'] for bind in json.loads(session.ipc('wm', '--binds'))}

        def ipc(*args):
            return lambda: session.ipc(*args)

        # What brings the state, and what is true before and after a save.
        rows = {
            'a started chain': (lambda: tap('w', SUPER), lambda: keys() == ['super+w']),
            'a locked table': (lambda: (tap('m', SUPER), tap('x')), lambda: keys() == ['super+m']),
            'a held repeat': (lambda: send(f'modifiers {SUPER}', f'key {KEYS["r"]} 1'), fires),
            'a dimmed screen': (lambda: session.wait(lambda: stream.session['idle'], 'the dim'),
                                lambda: stream.session['idle'] == 'dim'),
            'a config value': (ipc('config', 'border_width', '9'), lambda: session.ipc('config', 'border_width') == '9'),
            'a scoped value': (ipc('config', '-m', SCREEN, 'window_gap', '8'),
                               lambda: session.ipc('config', '-m', SCREEN, 'window_gap') == '8'),
            'a scale': (ipc('monitor', '--scale', '2'), lambda: screen()['scale'] == 2),
            'a name': (ipc('monitor', '-n', 'mine'), lambda: screen()['name'] == 'mine'),
            'a policy': (ipc('group', '--policy', 'main', 'collapse'), lambda: '"collapse"' in session.ipc('query', '-R')),
            'a bind': (ipc('wm', '--bind', 'super+t', '--', 'mine'), lambda: binds()['super+t'] == 'mine'),
            'no bind': (ipc('wm', '--unbind', 'super+g'), lambda: 'super+g' not in binds()),
            'no rule': (ipc('rule', '-r', 'all'), lambda: 'calm-rule' not in session.ipc('rule', '-l')),
        }
        lost = []
        for name, (enter, holds) in rows.items():
            for changed in ({}, {'other': f'config("scratchpad.spawn_command", "{name}")'}):
                # Each row starts from the file, with no key down and no chain.
                send(f'key {KEYS["r"]} 0', 'modifiers 0')
                tap('escape')
                session.ipc('wm', '-r')
                save(screen=None)
                save(screen=LINES['screen'])
                enter()
                session.ipc('query', '-M')
                stream.catch_up()
                assert holds(), f'{name}: not there before the save'
                patches = save(**changed)
                what = 'another line' if changed else 'the same file'
                parts = {key for patch in patches for key in patch} - {'type', 'revision', 'session'}
                if parts and not changed:
                    lost.append(f'{name}: {what} changed the {parts}')
                if name == 'a dimmed screen' and not all(patch['session']['idle'] for patch in patches):
                    lost.append(f'{name}: {what} woke it')
                try:
                    assert holds()
                except AssertionError:
                    lost.append(f'{name}: lost by {what}')
        send(f'key {KEYS["r"]} 0', 'modifiers 0')
        assert not lost, '\n' + '\n'.join(lost)

        # A line that changed wins over the value of a command.
        save(border='config("border_width", 5)', scoped=f'config_for("{SCREEN}", "window_gap", 6)',
             screen=f'monitor("{SCREEN}", {{scale = 1.25, name = "new"}})', taken='bind("super+t", "file")',
             rule='rule("calm-rule", {state = "tiled"})', role=f'role("other", {{identity = "{SCREEN}"}})')
        values = [session.ipc('config', 'border_width'), session.ipc('config', '-m', 'new', 'window_gap')]
        assert values == ['5', '6'], values
        assert (screen()['scale'], screen()['name'], screen()['role']) == (1.25, 'new', 'other'), screen()
        assert binds()['super+t'] == '/bin/sh -c file'
        assert 'state=tiled' in session.ipc('rule', '-l')
        # A dropped line goes to the default, but not over the value of a command.
        session.ipc('config', 'border_width', '9')
        save(border=None, scoped=None, taken=None, rule=None, role=None)
        values = [session.ipc('config', 'border_width'), session.ipc('config', '-m', 'new', 'window_gap')]
        assert values == ['9', '0'] and screen()['role'] == '', (values, screen())
        assert 'super+t' not in binds() and 'calm-rule' not in session.ipc('rule', '-l')

        # wm -r drops what the file set, and the next reload brings it back, also from the same file.
        save(border='config("border_width", 7)', rule=LINES['rule'])
        session.ipc('wm', '-r')
        assert session.ipc('config', 'border_width') == '2'
        save()
        assert session.ipc('config', 'border_width') == '7' and 'calm-rule' in session.ipc('rule', '-l')
        assert 'super+w;h' in binds()
        driver.stdin.close()
        driver.wait()


def dropped_monitor_fields():
    """A field of monitor() that the file drops takes the value of a new screen again."""
    side = 'unknown:unknown:HEADLESS-2'
    with Session(WLR_HEADLESS_OUTPUTS='2') as session:
        def save(fields=''):
            line = f'monitor("{side}", {{{fields}}})\n' if fields else ''
            (session.path/'config/shale/init.lua').write_text(line)
            session.signal(signal.SIGUSR1)
            for screen in json.loads(session.ipc('query', '-M', '--json')):
                if screen['connector'] == 'HEADLESS-2':
                    return {key: screen[key] for key in ('name', 'scale', 'transform', 'mirror_of', 'rectangle')}

        start = save()
        lost = []
        every = 'name = "side", scale = 2, transform = "90", pos = {0, 900}'
        # The last two are a mirror of the first screen and a screen that is off.
        for fields in ('name = "side"', 'scale = 2', 'transform = "90"', 'pos = {0, 900}', every,
                       'name = "side", pos = {9, 9}, scale = 2', every + ', enabled = false'):
            assert save(fields) != start, fields
            back = save()
            if back != start:
                lost.append(f'{fields}: dropped, but the screen is {back}')
        assert not lost, '\n' + '\n'.join(lost)

        # A screen that a reload turns on has all fields of the file, also those that did not change.
        on = save(every)
        for away in ('enabled = false', 'enabled = false, ' + every):
            save(away)
            assert save(every) == on, away
        # The value of a command stays.
        save(every)
        session.ipc('monitor', 'side', '-n', 'mine')
        session.ipc('monitor', 'mine', '--scale', '1.5', '--pos', '0,800')
        got = save()
        assert (got['name'], got['scale'], got['rectangle']['y']) == ('mine', 1.5, 800), got
        assert got['transform'] == 'normal', got


main()
dropped_monitor_fields()
