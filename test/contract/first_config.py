#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The config that shale has by itself, contrib/init.lua. With an empty home, and with a config that is broken, each of
its keys works: a stranger can open a terminal, go around, write a config, load it and quit. So does contrib/examples."""
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Keyboard, Session  # noqa: E402

KEYS = {'Return': 28, 'space': 57, 'Left': 105, 'Down': 108, 'Up': 103, 'Right': 106,
        **{str(i): i + 1 for i in range(1, 10)}, '0': 11, **{letter: 16 + i for i, letter in enumerate('qwertyuiop')},
        **{letter: 30 + i for i, letter in enumerate('asdfghjkl')}}
SHIFT, CTRL, SUPER = 1, 4, 64
# Each program of the config, as a client that opens one window with its name. What a terminal runs, it runs before that.
PROGRAM = '''#!/bin/sh
[ "${1-}" != -e ] || { shift; SHELL=true "$@" >"$XDG_RUNTIME_DIR/said"; }
mkfifo "$XDG_RUNTIME_DIR/words.$$" && exec 3<>"$XDG_RUNTIME_DIR/words.$$"
echo "open ${0##*/}$(ls -d "$XDG_RUNTIME_DIR"/words.* | wc -l)" >&3
exec "$WAYLAND_CLIENT_BIN" <&3 >/dev/null
'''
# What the first terminal says of the keys, which it has from the binds.
SAID = {'Terminal': 'Super+Enter', 'Launcher': 'Super+D', 'Close the window': 'Super+Q', 'Reload the config': 'Super+Shift+R',
        'Quit': 'Super+Shift+E, twice within a second'}
MORE = 'config("border_width", 7) bind("super+x", "true")\n'


class First(Session):
    def __init__(self, text):
        super().__init__()
        self.quit = lambda: Session.ipc(self, 'wm', '-q')  # when the test fails
        init = self.path/'config/shale/init.lua'
        init.write_text(text) if text is not None else init.unlink()
        self.init = init
        tools = self.path/'tools'
        tools.mkdir()
        for name in 'foot', 'fuzzel':
            (tools/name).write_text(PROGRAM)
            (tools/name).chmod(0o755)
        contrib = Path(__file__).resolve().parents[2]/'contrib'
        shutil.copy(contrib/'shale-keys', tools)
        self.copy = self.path/'share/shale/init.lua'  # as it is installed: a config to begin with
        self.copy.parent.mkdir(parents=True)
        shutil.copy(contrib/'init.lua', self.copy)
        self.env['PATH'] = f"{tools}:{Path(os.environ['SHALEC_BIN']).parent}:{self.env['PATH']}"

    def ipc(self, *args):
        return self.quit() if args == ('wm', '-q') else super().ipc(*args)  # the session ends by its key

    def windows(self):
        return {w['app_id']: w for w in self.state().windows.values()}

    def shown(self):
        """What a key can change: each window with its place, the one with the keyboard, the workspace and the Overview."""
        state = self.state()
        windows = {w['app_id']: (w['state'], w['fullscreen'], state.workspaces[str(state.subspaces[str(w['subspace'])]['workspace'])]['name'],
                                 (w['box']['x'], w['box']['y'])) for w in state.windows.values()}
        focus = state.focus
        window = state.windows.get(str(focus['window']), {}).get('app_id')
        subspace = state.subspaces[str(focus['subspace'])]
        return windows, window, state.workspaces[str(subspace['workspace'])]['name'], bool(state.overview)


def run(text, errors, settings):
    with First(text) as session:
        send = Keyboard(session)

        def tap(keys):
            *modifiers, key = keys.split('+')
            send.tap(KEYS[key], SUPER + SHIFT * ('shift' in modifiers) + CTRL * ('ctrl' in modifiers))

        def after(keys, what, condition):
            """Taps the keys, and waits for what they do."""
            tap(keys)
            session.wait(lambda: condition(*session.shown()), lambda: f'{keys}: {what}, there is {session.shown()}')

        assert [error.split(':', 1)[1] for error in session.config_errors()] == errors, session.config_errors()
        got = [session.ipc('config', key) for key in ('outer_gap', 'inner_gap', 'border_width')]
        assert got == settings, got
        if text is None:  # a stranger does not know the keys, so the first terminal opens by itself
            session.wait(lambda: session.shown()[1] == 'foot1', lambda: f'no first terminal, there is {session.shown()}')
            said = (Path(session.env['XDG_RUNTIME_DIR'])/'said').read_text()
            lines = [line.strip().split('  ', 1) for line in said.splitlines() if line.startswith('    ') and '  ' in line.strip()]
            assert {label: keys.strip() for label, keys in lines} == SAID and f'{session.copy} {session.init}' in said, said
        else:
            after('Return', 'a terminal', lambda windows, focus, *_: focus == 'foot1')
        after('Return', 'two terminals', lambda windows, focus, *_: focus == 'foot2')
        after('d', 'a launcher', lambda windows, focus, *_: focus == 'fuzzel3')
        after('q', 'it is closed', lambda windows, *_: windows.keys() == {'foot1', 'foot2'})
        for there, back in ('h', 'l'), ('Left', 'Right'):
            after(there, 'the left window', lambda windows, focus, *_: focus == 'foot1')
            after(back, 'the right window', lambda windows, focus, *_: focus == 'foot2')
        left, right = (session.windows()[name]['box']['x'] for name in ('foot1', 'foot2'))
        assert left < right, (left, right)
        for there, back in ('h', 'l'), ('Left', 'Right'):
            after('shift+' + there, 'it moves left', lambda windows, *_: windows['foot2'][3][0] == left)
            after('shift+' + back, 'it moves right', lambda windows, *_: windows['foot2'][3][0] == right)
        session.ipc('node', session.windows()['foot2']['id'], '-D', session.windows()['foot1']['id'], 'south')
        low, high = (session.windows()[name]['box']['y'] for name in ('foot2', 'foot1'))
        assert low > high, (low, high)
        for there, back in ('k', 'j'), ('Up', 'Down'):
            after(there, 'the upper window', lambda windows, focus, *_: focus == 'foot1')
            after(back, 'the lower window', lambda windows, focus, *_: focus == 'foot2')
            after('shift+' + there, 'it moves up', lambda windows, *_: windows['foot2'][3][1] == high)
            after('shift+' + back, 'it moves down', lambda windows, *_: windows['foot2'][3][1] == low)
        after('f', 'fullscreen', lambda windows, *_: windows['foot2'][1])
        after('f', 'no fullscreen', lambda windows, *_: not windows['foot2'][1])
        after('space', 'it floats', lambda windows, *_: windows['foot2'][0] == 'floating')
        after('t', 'it is tiled', lambda windows, *_: windows['foot2'][0] == 'tiled')
        after('o', 'the Overview', lambda *shown: shown[3])
        after('o', 'no Overview', lambda *shown: not shown[3])
        for i in '2345678901':
            after(i, 'the workspace', lambda windows, focus, workspace, _: workspace == i)
        for i in '34567890':
            after('shift+' + i, 'the window is there', lambda windows, *_: windows['foot2'][2] == i)
            after(i, 'the workspace', lambda windows, focus, workspace, _: (focus, workspace) == ('foot2', i))
        after('ctrl+q', 'it is killed', lambda windows, *_: windows.keys() == {'foot1'})

        # The first own config: two lines are enough, and its values are the only ones.
        session.init.write_text(MORE)
        tap('shift+r')
        session.wait(lambda: session.ipc('config', 'border_width') == '7', 'the new config')
        assert session.config_errors() == [] and session.ipc('config', 'outer_gap') == '0', session.config_errors()
        # Without its bind the binds are back, and nothing else of the built-in config.
        session.init.write_text(MORE.split(' bind')[0])
        session.signal(10)
        assert (session.ipc('config', 'border_width'), session.ipc('config', 'outer_gap')) == ('7', '0')
        assert session.windows().keys() == {'foot1'}, 'only the start opens a terminal'
        tap('shift+e')  # once is a slip of the finger
        assert session.state().session['chain'], 'the first of two'
        session.quit = lambda: send(f'modifiers {SUPER + SHIFT}', f'key {KEYS["e"]} 1')
    print(f'{"an empty home" if text is None else "a broken config"} PASS')


# What a command answers that is right, but has nothing to do here.
IDLE = ('no matching node', 'nothing to move toward', 'no such monitor', 'only a canvas has a view',
        '-r next|prev steps the width')


def run_examples():
    """All examples over the first config, on two monitors: no error, and shale knows the command of each key."""
    contrib = Path(__file__).resolve().parents[2]/'contrib'
    session = Session(WLR_HEADLESS_OUTPUTS='2')
    config = session.path/'config/shale'
    shutil.copytree(contrib/'plugins', config/'plugins')
    shutil.copytree(contrib/'examples', config, dirs_exist_ok=True)
    names = [example.stem for example in sorted((contrib/'examples').glob('*.lua'))]
    (config/'init.lua').write_text((contrib/'init.lua').read_text() + ''.join(f'require("{name}")\n' for name in names))
    with session:
        client = session.client()
        client('open', 'a')
        client('open', 'b')
        commands = [bind['command'].split('shalec ', 1)[1].split() for bind in json.loads(session.ipc('wm', '--binds'))
                    if bind['command'].startswith(('shalec ', '/bin/sh -c shalec '))]
        commands.sort(key=lambda words: '--close' in words)  # it leaves no window for the others
        keyboard = Keyboard(session)
        for private in True, False:  # Super+I, the key of a function
            keyboard.tap(23, SUPER)
            session.wait(lambda: [w['private'] for w in session.state().windows.values()] == [False, private], f'private: {private}')
        first = next(iter(session.state().windows))
        for words in commands:
            session.command('node', first, '-w', '1', '-t', 'floating' if '--place' in words else 'tiled', '-f')
            if words not in (['wm', '-q'], ['node', '-c'], ['node', '-k']):  # run() has these
                done = session.command(*words)
                assert done['ok'] or done['error'].startswith(IDLE), (words, done['error'])
        keyboard.tap(191)  # XF86TouchpadToggle, the key of a function
        assert session.ipc('config', '-i', 'type:touchpad', 'input.enabled') == 'false'
        assert session.config_errors() == [], session.config_errors()
    print(f'{len(names)} examples with {len(commands)} commands PASS')


def run_nested():
    """A session without a GPU has no buffer for a shale in a window. That one says so and ends."""
    with Session() as session:
        inside = session.env | {'WLR_BACKENDS': 'wayland', 'WAYLAND_DISPLAY': session.env['WAYLAND_DISPLAY']}
        nested = subprocess.run([os.environ['SHALE_BIN']], env=inside, capture_output=True, text=True, timeout=30)
        assert nested.returncode == 1 and 'shale cannot run nested without a GPU' in nested.stderr, (nested.returncode, nested.stderr[-800:])
    print('nested without a GPU PASS')


def main():
    run(None, [], ['8', '8', '2'])
    run('config("border_width", 5)\nthis is not lua\n', ["2: '=' expected near 'is'"], ['0', '0', '2'])
    run_examples()
    run_nested()


main()
