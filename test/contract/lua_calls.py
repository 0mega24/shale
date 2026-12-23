#!/usr/bin/env python3
"""A key can call a Lua function. One that loops, fails or would block costs only that call: shale reports it and the
next key works."""
import json
import os
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Keyboard, Session  # noqa: E402
from stream import Stream  # noqa: E402

F1, ESCAPE, F12 = 59, 1, 88
MODULE = 'return { fail = function() error("in a module") end, ok = function() return 5 end }'
# What is wrong, the body of the function, and what the error says.
BAD = [
    ('a loop', 'while true do end', 'exceeded 100 ms'),
    ('a loop that catches errors', 'while true do pcall(function() while true do end end) end', 'exceeded 100 ms'),
    ('a loop in a coroutine', 'coroutine.wrap(function() while true do end end)()', 'exceeded 100 ms'),
    ('an error', 'error("boom")', 'init.lua:LINE: boom'),
    ('an error that is a table', 'error({})', 'unknown Lua error'),
    ('an error in a module', 'module.fail()', 'module.lua:1: in a module'),
    ('a command', 'os.execute("sleep 60")', 'execute would stop shale'),
    ('the output of a command', 'io.popen("sleep 60"):read("*a")', 'popen would stop shale'),
    ('a pipe from the load', 'pipe:read("*a")', 'read would stop shale'),
    ('a named pipe', 'io.open(fifo)', 'open would stop shale'),
    ('the lines of a named pipe', 'for _ in io.lines(fifo) do end', 'lines would stop shale'),
    ('a named pipe as Lua', 'dofile(fifo)', 'dofile would stop shale'),
    ('the standard input', 'io.read()', 'read would stop shale'),
    ('the end of the process', 'os.exit(1)', 'exit would stop shale'),
    ('a call into C', 'require("ffi").C.sleep(60)', "require('ffi') works only while"),
    ('compiled code', 'jit.on()', "'jit'"),
    ('no limit', 'debug.sethook()', "'sethook'"),
    ('a config call', 'config("border_width", 9)', 'config() works only while the config loads'),
    ('a bind', 'bind("F2", "true")', 'bind() works only while the config loads'),
    ('no such command', 'shale.run("fly")', "unknown subject 'fly'"),
    ('a command that fails', 'shale.run("node", "-f", "west")', 'init.lua:LINE: '),
    ('a word that is no text', 'shale.run("node", "\\255")', 'word 2 is not UTF-8 text'),
    ('no words', 'shale.run()', '1 to 64 words'),
    ('a stream', 'shale.run("stream")', 'init.lua:LINE: '),
]


def main():
    with Session() as session:
        fifo = session.path/'fifo'
        os.mkfifo(fifo)
        folder = session.path/'config/shale'
        (folder/'module.lua').write_text(MODULE)
        head = ('module = require("module")\npipe = io.popen("sleep 60 & echo $!")\nchild = pipe:read("*n")\n'
                f'fifo = "{fifo}"\n')

        def save(*lines):
            (folder/'init.lua').write_text(head + '\n'.join(lines) + '\n')
            session.signal(signal.SIGUSR1)
            assert errors() == [], errors()

        def errors():
            return json.loads(session.ipc('wm', '-d'))['config_errors']

        def width():
            return session.ipc('config', 'border_width')

        press = Keyboard(session)
        good = 'shale.run("config", "border_width", shale.run("config", "border_width") + 1)'
        wrong = []
        for name, body, want in BAD:
            save(f'bind("F1", function() {body} end)', f'bind("F12", function() {good} end)')
            before = int(width())
            press.tap(F1)
            press.tap(F1)  # the same error again is one line in the list
            press.tap(F12)
            got = errors()
            want = want.replace('LINE', str(head.count('\n') + 1))
            if len(got) != 1 or "bind('F1'): " not in got[0] or want not in got[0]:
                wrong.append(f'{name}: {got}')
            if int(width()) != before + 1:
                wrong.append(f'{name}: the next key does not work')
        assert not wrong, '\n' + '\n'.join(wrong)

        # A call can take away the bind that calls it, also in a chain and while the key repeats.
        repeat = '{repeat_delay_ms = 1, repeat_interval_ms = 1}'
        for keys, codes in (('F1', [F1]), ('F12;F1', [F12, F1]), ('F12:F1', [F12, F1])):
            for drop in ('shale.run("wm", "-r")', f'shale.run("wm", "--unbind", "{keys}")'):
                save(f'bind("{keys}", function() {drop} end, {repeat})')
                for code in codes:
                    press(f'key {code} 1')
                press(*(f'key {code} 0' for code in codes))
                assert keys not in session.ipc('wm', '--binds') and errors() == [], (keys, drop)
                press.tap(ESCAPE)

        # A call that fails ends the repeat.
        save('calls = 0', 'bind("F1", function() calls = calls + 1; shale.run("config", "border_width", calls) '
             f'error("x") end, {repeat})')
        press(f'key {F1} 1')
        assert {width() for _ in range(100)} == {'1'}
        press(f'key {F1} 0')

        # The event stream tells of an error in a call.
        save('bind("F1", function() error("told") end)')
        stream = Stream(session)
        stream.apply()
        session.watch(stream.socket, stream.catch_up)
        press.tap(F1)
        session.wait(lambda: 'told' in ''.join(stream.session['config']['errors']), 'the error')

        # A reload while the key is down: the repeat goes on, with the function of the new file.

        def name():
            return next(iter(stream.screens.values()))['name']

        save(f'bind("F1", function() shale.run("monitor", "-n", "one") end, {repeat})')
        press(f'key {F1} 1')
        session.wait(lambda: name() == 'one', 'the function')
        save(f'bind("F1", function() shale.run("monitor", "-n", "two" .. module.ok()) end, {repeat})')
        session.wait(lambda: name() == 'two5', 'the function of the new file')
        press(f'key {F1} 0')

        # A call starts the reload of its own state. The list of binds says where a function is.
        save(f'bind("F1", function() shale.spawn("kill -USR1 {session.server.pid}") end)')
        assert {'keys': 'F1', 'command': 'function init.lua:5'} in json.loads(session.ipc('wm', '--binds'))
        (folder/'init.lua').write_text('bind("F1", "echo new")')
        loads = stream.session['config']['loads']
        press.tap(F1)
        session.wait(lambda: stream.session['config']['loads'] > loads, 'the reload')
        assert 'echo new' in session.ipc('wm', '--binds')
        press.close()


main()
