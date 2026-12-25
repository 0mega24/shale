#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""plugin() runs a folder of Lua beside init.lua with options. A broken plugin costs only itself."""
import json
import shutil
import signal
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Session  # noqa: E402
from stream import Stream  # noqa: E402

INIT = 'config("animation.profile", "none")\nplugin("good", {key = "F1"})\n%s\nbind("F3", "true")\n'
GOOD = 'local util = require("plugins.good.util")\nreturn function(options) util.bind(options.key) end\n'
# What is wrong, the call, the plugin, and what the error says.
BAD = [
    ('no folder', 'plugin("none")', None, "module 'plugins.none' not found"),
    ('no Lua', 'plugin("bad")', 'return function(', "error loading module 'plugins.bad'"),
    ('an error in the file', 'plugin("bad")', 'bind("F2", "true") error("boom")', 'bad/init.lua:1: boom'),
    ('an error in the function', 'plugin("bad")', 'return function() bind("F2", "true") error("boom") end',
     'bad/init.lua:1: boom'),
    ('a loop', 'plugin("bad")', 'return function() bind("F2", "true") while true do end end', 'exceeded 500 ms'),
    ('a loop in the file', 'plugin("bad")', 'bind("F2", "true") while true do end', 'exceeded 500 ms'),
    ('no function', 'plugin("bad")', 'bind("F2", "true") return {}', 'must return a function'),
    ('options that are no table', 'plugin("bad", 5)', 'return function() bind("F2", "true") end', 'table expected'),
    ('a path', 'plugin("../bad")', 'return function() bind("F2", "true") end', "'../bad' is no name of a folder"),
    ('a switch that is no boolean', 'plugin("bad", {enabled = 0})', 'return function() bind("F2", "true") end',
     "'enabled' must be a boolean"),
    ('a file that sets something first', 'plugin("bad")', 'bind("F2", "true") command("bad", print) return function() error("boom") end',
     'bad/init.lua:1: boom'),
    ('no name', 'plugin()', None, 'string expected'),
]


def keys(session):
    return {bind['keys'] for bind in json.loads(session.ipc('wm', '--binds'))} - {'super+Tab'}  # built in


def write(session, name, text, file='init.lua'):
    folder = session.path/'config/shale/plugins'/name
    folder.mkdir(parents=True, exist_ok=True)
    (folder/file).write_text(text)


def prepare(session, line='', bad=None):
    write(session, 'good', GOOD)
    write(session, 'good', 'return {bind = function(key) bind(key, "true") end}', 'util.lua')
    if bad is not None:
        write(session, 'bad', bad)
    (session.path/'config/shale/init.lua').write_text(INIT % line)


def broken():
    wrong = []

    def look(session, name, want):
        got = session.config_errors()
        if len(got) != 1 or want not in got[0]:
            wrong.append(f'{name}: {got}')
        if keys(session) != {'F1', 'F3'}:
            wrong.append(f'{name}: the binds are {keys(session)}')
        answer = session.refused('lua', 'bad')
        if answer != "no command 'bad': no command() in the config":
            wrong.append(f'{name}: {answer}')

    for name, line, text, want in BAD:
        session = Session()
        prepare(session, line, text)
        with session:
            look(session, f'{name}, at the start', want)
            prepare(session)
            session.signal(signal.SIGUSR1)
            assert session.config_errors() == [], session.config_errors()
            prepare(session, line)
            session.signal(signal.SIGUSR1)
            look(session, f'{name}, in a reload', want)
    assert not wrong, '\n' + '\n'.join(wrong)


def reload():
    with Session() as session:
        prepare(session, 'plugin("bad")', 'return function(options) bind(options.key or "F2", "true") end')
        session.signal(signal.SIGUSR1)
        assert session.config_errors() == [] and keys(session) == {'F1', 'F2', 'F3'}, keys(session)
        # A file that does not load any more: the last good text runs in its place.
        write(session, 'bad', 'return function(')
        session.signal(signal.SIGUSR1)
        assert len(session.config_errors()) == 1 and keys(session) == {'F1', 'F2', 'F3'}, (session.config_errors(), keys(session))
        # What a broken plugin was the first to load is there for the next one that needs it.
        (session.path/'config/shale/shared.lua').write_text('bind("F4", "true")')
        prepare(session, 'plugin("bad") require("shared")', 'return function() require("shared") error("boom") end')
        session.signal(signal.SIGUSR1)
        assert len(session.config_errors()) == 1 and keys(session) == {'F1', 'F3', 'F4'}, (session.config_errors(), keys(session))
        # A plugin that is off is not read.
        prepare(session, 'plugin("bad", {enabled = false})')
        session.signal(signal.SIGUSR1)
        assert session.config_errors() == [] and keys(session) == {'F1', 'F3'}, (session.config_errors(), keys(session))
        # A plugin that the file does not name any more is gone.
        prepare(session)
        session.signal(signal.SIGUSR1)
        assert session.config_errors() == [] and keys(session) == {'F1', 'F3'}, keys(session)


def with_plugins(config):
    session = Session(config)
    shutil.copytree(ROOT/'contrib/plugins', session.path/'config/shale/plugins')
    return session


def smart_gaps():
    """contrib/plugins/smart_gaps."""
    with with_plugins('plugin("smart_gaps", {gap = 20})\n') as session:
        def boxes():
            session.ipc('query', '-T')  # the hook runs at the end of a turn
            return sorted((w['box']['x'], w['box']['width'])
                          for w in session.state().listed() if w['state'] == 'tiled')
        client = session.client()
        client('open', 'one')
        alone = boxes()
        client('open', 'two')
        two = boxes()
        assert two[0][0] == 20, two
        session.ipc('node', 'focused', '-t', 'floating')
        assert boxes() == alone, ('one window floats', boxes(), alone)
        session.ipc('node', 'focused', '-t', 'tiled')
        assert boxes() == two, ('it is a tile again', boxes(), two)
        client('close', 'two')
        assert boxes() == alone and alone[0][0] == 0, (boxes(), alone)
        assert session.config_errors() == [], session.config_errors()


def quiet():
    """contrib/plugins/quiet: however the time ends, no window stays on the workspace later."""
    with with_plugins('config("dim_unfocused.strength", 0.1)\nrule("dialog", {state = "floating"})\n'
                      'rule("elsewhere", {workspace = "two"})\nworkspace("one", {"any"}) workspace("two", {"any"}) workspace("later", {"any"})\n'
                      'plugin("quiet", {done = "echo done >>$XDG_RUNTIME_DIR/done", dim = 0.6})\n') as session:
        client = session.client()
        stream = Stream(session)
        stream.apply()
        session.watch(stream.socket, stream.catch_up)
        init = session.path/'config/shale/init.lua'
        done = session.path/'done'

        def places():
            names = {subspace['id']: subspace['name'] for subspace in stream.subspaces.values()}
            return {window['app_id']: names[window['subspace']] for window in stream.windows.values()}

        def state():
            focus = stream.focus['window'] and stream.windows[str(stream.focus['window'])]['app_id']
            return places(), focus, float(session.ipc('config', 'dim_unfocused.strength'))

        def work():
            window = next(w['id'] for w in stream.windows.values() if w['app_id'] == 'work')
            session.ipc('node', str(window), '-f')

        def ended():
            return done.read_text().count('done') if done.exists() else 0

        def wait_for_end(before):
            last = time.monotonic() + HANG
            while ended() == before:  # no event tells of a file
                assert time.monotonic() < last, 'nothing tells of the end'
                time.sleep(0.01)
            session.ipc('query', '-T')  # the stream has it before this answer
            session.poll()

        def edit():
            init.write_text(init.read_text() + '-- changed\n')
            session.signal(signal.SIGUSR1)

        for name in ('first', 'work'):
            client('open', name)
        home = {'first': 'one', 'work': 'one'}
        ends = [('a second call', lambda: session.ipc('lua', 'quiet'), True),
                ('a reload', lambda: session.signal(signal.SIGUSR1), False),
                ('a reload of a changed file', edit, False)]
        for what, end, tells in ends:
            for look in (False, True):  # the user can be on the subspace later when it ends
                work()
                assert session.ipc('lua', 'quiet', '60') == 'quiet for 60 minutes'
                client('open', 'new')
                session.wait(lambda: places().get('new') == 'later', lambda: f'{what}: {places()}')
                assert state()[1] == 'work', (what, state())
                for name in ('dialog', 'elsewhere'):
                    client('open', name)
                want = home | {'new': 'later', 'dialog': 'one', 'elsewhere': 'two'}
                session.wait(lambda: places() == want, lambda: f'{what}: {places()}')
                assert state()[2] == 0.6, (what, state())
                if look:
                    session.ipc('subspace', '-f', 'later')
                before = ended()
                end()
                session.wait(lambda: 'later' not in places().values(), lambda: f'{what}: {state()}')
                want['new'] = 'two' if look else 'one'  # it comes along to the next subspace
                assert state()[0] == want and state()[2] == 0.1, (what, look, state())
                if tells:
                    wait_for_end(before)
                for name in ('new', 'dialog', 'elsewhere'):
                    client('close', name)
        work()
        before, loads = ended(), stream.session['config']['loads']
        assert session.ipc('lua', 'quiet', '0.005') == 'quiet for 0.005 minutes'
        wait_for_end(before)
        session.wait(lambda: state() == (home, 'work', 0.1), lambda: f'the end: {state()}')
        session.ipc('config', 'dim_unfocused.strength', '0.3')
        edit()
        session.wait(lambda: stream.session['config']['loads'] > loads, 'the reload')
        time.sleep(0.1)  # the plugin looks 10 ms after it
        assert state() == (home, 'work', 0.3), 'a reload brought an old value back'
        answer = session.refused('lua', 'quiet', 'long')
        assert 'quiet takes a number of minutes' in answer and session.config_errors() == [], (answer, session.config_errors())
        assert state()[2] == 0.3, state()


broken()
reload()
smart_gaps()
quiet()
