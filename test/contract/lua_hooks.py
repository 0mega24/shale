#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""on() calls a Lua function after a change. The function gets the objects of the event stream. One that loops, fails
or would block costs only itself, and what a hook changes calls no hook. shale.after() calls one later."""
import json
import os
import re
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

KINDS = {'monitor': 'monitors', 'workspace': 'workspaces', 'subspace': 'subspaces', 'window': 'windows', 'tab': 'tabs', 'device': 'devices',
         'focus': 'focus', 'stack': 'stack', 'session': 'session', 'card': 'cards', 'overview': 'overview',
         'thumbnail': 'thumbnails', 'pick_place': 'pick_place'}
# Lua has one empty table and no null in it: plain() below takes the same from the stream.
HEAD = '''
local function text(v)
    if type(v) == "string" then return string.format("%q", v):gsub("\\\\\\n", "\\\\n") end
    if type(v) ~= "table" then return v == nil and "null" or tostring(v) end
    local parts = {}
    for key, value in pairs(v) do
        parts[#parts + 1] = #v > 0 and text(value) or '"' .. key .. '":' .. text(value)
    end
    return (#v > 0 and "[%s]" or "{%s}"):format(table.concat(parts, ","))
end
function named(objects)  -- a table by id is no list
    if not objects then return nil end
    local names = {}
    for id, object in pairs(objects) do names[tostring(id)] = object end
    return names
end
function log(value)
    local file = io.open(LOG, "a")
    file:write((text(value)), "\\n")
    file:close()
end
'''
# What is wrong, the body of the function, and what the error says.
BAD = [
    ('a loop', 'while true do end', 'exceeded 100 ms'),
    ('a loop that catches errors', 'while true do pcall(function() while true do end end) end', 'exceeded 100 ms'),
    ('an error', 'error("boom")', 'init.lua:LINE: boom'),
    ('a command', 'os.execute("sleep 60")', 'execute would stop shale'),
    ('a command that fails', 'shale.run("node", "-f", "west", "-f", "west")', 'init.lua:LINE: '),
    ('a hook in a hook', 'on("window", print)', 'on() works only while the config loads'),
    ('no such kind', 'shale.get("windows")', "no kind 'windows'"),
]
# What the load refuses, and what the error says.
REFUSED = [
    ('on("windows", print)', "no kind 'windows'"),
    ('on("window")', 'function expected'),
    ('on("window", "echo")', 'function expected'),
    ('shale.get("window")', 'works only in a function'),
    ('shale.after(10)', 'function expected'),
    ('shale.after(9, print)', 'the time of shale.after() must be'),
    ('shale.after(86400001, print)', 'the time of shale.after() must be'),
    ('shale.after(0/0, print)', 'the time of shale.after() must be'),
    ('shale.after("soon", print)', 'the time of shale.after() must be'),
    ('for i = 1, 65 do shale.after(86400000, print) end', '64 functions wait already'),
]
# What starts the timers, and what they log. On a busy machine all that are due run in one turn, in the order of their
# time. So the row ends after ten steps of 10 ms, each started by the one before, and not after 100 ms: a row with
# such steps would lose that race. A hook sees one change for each turn.
TIMERS = [
    ('by time', 'shale.after(30, function() log("late") end) shale.after(10, function() log("soon") end)', ['soon', 'late']),
    ('again', 'n = 0 function tick() n = n + 1 log(n) if n < 3 then shale.after(10, tick) end end shale.after(10, tick)',
     [1, 2, 3]),
    ('stopped', 'local stop = shale.after(20, function() log("no") end) stop() stop()', []),
    ('stopped by another', 'local stop = shale.after(30, function() log("no") end) shale.after(10, function() log(1) stop() end)',
     [1]),
    ('stopped too late', 'local stop stop = shale.after(10, function() stop() log(1) end) '
     'shale.after(20, function() stop() log(2) end)', [1, 2]),
    ('an error', 'shale.after(10, function() error("boom") end) shale.after(20, function() log(1) end)', [1]),
    ('a slow one', 'shale.after(10, function() while true do end end) shale.after(20, function() log(1) end)', [1]),
    ('slow ones, never three in a row', 'for i = 1, 6 do shale.after(10 * i, function() while i % 3 > 0 do end log(i) end) end',
     [3, 6]),
    ('64 at once', 'for i = 1, 63 do shale.after(10, function() log(1) end) end', [1] * 63),
    ('a hook', 'shale.after(10, function() shale.run("subspace", "-l", "monocle") '
     'shale.after(10, function() shale.run("subspace", "-l", "tree") end) end)', ['monocle', 'tree']),
]


def plain(value):
    if isinstance(value, dict):
        return {key: plain(v) for key, v in value.items() if v is not None}
    if isinstance(value, list):
        return [plain(v) for v in value] or {}
    return value


class Hooks:
    def __init__(self, session):
        self.session = session
        self.log = session.path/'hooks.log'
        self.log.write_text('')

    def save(self, *lines, errors=0):
        text = f'config("animation.profile", "none")\nLOG = "{self.log}"\n{HEAD}' + '\n'.join(lines) + '\n'
        (self.session.path/'config/shale/init.lua').write_text(text)
        self.session.signal(signal.SIGUSR1)
        assert len(self.errors()) == errors, self.errors()
        self.log.write_text('')
        return text.count('\n')

    def errors(self):
        return self.session.config_errors()

    def lines(self):
        """What the hooks logged since the last call. A second command comes after the end of the turn."""
        self.session.ipc('query', '-T')
        self.session.ipc('query', '-T')
        lines = [json.loads(line) for line in self.log.read_text().splitlines()]
        self.log.write_text('')
        return lines


def timers():
    with Session() as session:
        hooks = Hooks(session)
        stream = Stream(session)
        stream.apply()
        session.watch(stream.socket, stream.catch_up)
        names = iter(range(1000))

        def run(start, *lines, by_command=False):
            """Returns what they logged and the errors."""
            end = f'end-{next(names)}'
            code = (f'{start} function step(n) shale.after(10, function() if n < 10 then step(n + 1) '
                    f'else shale.run("monitor", "-n", "{end}") end end) end step(1)')
            lines = ['on("subspace", function(new) log(new.layout) end)', *lines]
            if by_command:
                hooks.save(*lines, f'command("start", function() {code} end)')
                session.ipc('lua', 'start')
            else:
                empty = 'io.open(LOG, "w"):close()'  # the timers of the old file can run until here
                text = '\n'.join([f'LOG = "{hooks.log}"', empty, HEAD, *lines, code])
                (session.path/'config/shale/init.lua').write_text(text)
                session.signal(signal.SIGUSR1)
            session.wait(lambda: end in [monitor['name'] for monitor in stream.monitors.values()], end)
            return hooks.lines(), hooks.errors()

        wrong = []
        for name, start, want in TIMERS:
            for by_command in (False, True):
                got, errors = run(start, by_command=by_command)
                told = {'an error': 'shale.after(): ', 'a slow one': 'exceeded 100 ms',
                        'slow ones, never three in a row': 'exceeded 100 ms'}.get(name)
                if got != want or len(errors) != bool(told) or told and told not in errors[0]:
                    wrong.append(f'{name}, by a command: {by_command}: {got}, {errors}')
        assert not wrong, '\n' + '\n'.join(wrong)

        # A reload ends all of them.
        hooks.save('shale.after(50, function() log("old") end)')
        assert run('') == ([], [])

        # Too slow three times in a row: none of them runs until the next load, not even the one of the end.
        hooks.save('command("slow", function() for i = 1, 5 do shale.after(10 * i, function() log(i) while true do end end) '
                   'end end)', 'command("start", function() shale.after(10, function() log("no") end) end)')
        session.ipc('lua', 'slow')
        session.wait(lambda: 'three times in a row' in str(stream.session['config']['errors']), 'the end of the timers')
        session.ipc('lua', 'start')
        client = session.client()
        client('open', 'first')  # takes longer than the 10 ms
        assert hooks.lines() == [1, 2, 3], hooks.errors()
        assert run('shale.after(10, function() log("new") end)') == (['new'], [])


def exits():
    """on("exit"): once at each usual end, while the windows are there. No function of it holds the end up."""
    lines = ['on("exit", function() log("slow") while true do end end)', 'on("exit", function() error("boom") end)',
             'on("exit", function() os.execute("sleep 60") end)', 'on("exit", function() shale.after(10, function() log("late") end) end)',
             'on("exit", function(new, old) for _, w in pairs(shale.get("window")) do log({w.app_id, new == nil, old == nil}) end end)']
    for name, end in (('wm -q', lambda s: s.ipc('wm', '-q')), ('SIGTERM', lambda s: s.server.send_signal(signal.SIGTERM)),
                      ('SIGINT', lambda s: s.server.send_signal(signal.SIGINT)), ('--no-hooks', lambda s: s.server.send_signal(signal.SIGTERM))):
        session = Session(args=[name] if name == '--no-hooks' else [])
        session.__enter__()
        try:
            hooks = Hooks(session)
            session.client()('open', 'first')
            hooks.save(*lines)
            hooks.save(*lines)
            assert hooks.lines() == [], f'{name}: a reload is no end'
            start = time.monotonic()
            end(session)
            status = session.server.wait(20)
            took, got = time.monotonic() - start, [json.loads(line) for line in hooks.log.read_text().splitlines()]
            log = session.log.read_text(errors='replace')
            assert status == 0 and took < 10, f'{name}: {status} after {took:.1f} s'
            assert got == ([] if name == '--no-hooks' else ['slow', ['first', True, True]]), f'{name}: {got}'
            for want in 'exceeded 100 ms', ': boom', 'execute would stop shale':
                assert log.count(want) == (name != '--no-hooks'), f'{name}: {want}: {log[-2000:]}'
        finally:
            session.__exit__(True, None, None)  # it ended already


def lock_starts_again():
    """The example of docs/lua.md, with another program that locks."""
    text = (Path(__file__).resolve().parents[2]/'docs/lua.md').read_text()
    example = next(code for code in re.findall(r'```lua\n(.*?)```', text, re.S) if 'lock_program' in code)
    assert example.count('"swaylock"') == 1, example
    with Session() as session:
        hooks = Hooks(session)
        hooks.save('local spawn = shale.spawn shale.spawn = function(command) log("again") spawn(command) end',
                   'command("later", function() shale.after(600, function() shale.run("monitor", "-n", "unlocked") end) end)',
                   example.replace('swaylock', f'{os.environ["SHALEC_BIN"]} monitor -n died'))
        for end, want in ('unlocked', []), ('died', ['again']):
            locker = session.client()
            locker('lock')
            session.wait(lambda locker=locker: locker.take('locked'), 'the lock')
            if end == 'died':
                locker.kill()
            else:
                locker('unlock')
                session.ipc('lua', 'later')  # after the half second of the example
            session.wait(lambda end=end: end in [m['name'] for m in session.state().monitors.values()], end)
            assert hooks.lines() == want, end


def main():
    timers()
    exits()
    lock_starts_again()
    with Session() as session:
        hooks = Hooks(session)
        client = session.client()
        client('open', 'first')

        # The objects of a hook and of shale.get() are those of the stream. What is there at the load calls nothing.
        hooks.save(*(f'on("{kind}", function(new, old) log({{kind = "{kind}", new = new, old = old, '
                     f'all = named(shale.get("{kind}"))}}) end)' for kind in KINDS))
        stream = Stream(session)
        stream.apply()
        seen = {kind: plain(getattr(stream, name)) for kind, name in KINDS.items()}
        told, awake = set(), False
        for step in (lambda: client('open', 'second'), lambda: client('title', 'second', 'a"new\\title'),
                     lambda: (session.ipc('config', 'tabs.enabled', 'true'), session.ipc('node', 'focused', '--tab', 'last')),
                     lambda: session.ipc('node', '--tab-show', 'next'), lambda: session.ipc('node', '--untab'),
                     lambda: session.ipc('node', 'focused', '--pick-place'), lambda: (client('key', '1', '1'), client('key', '1', '0')),
                     lambda: client('inhibit', 'second'), lambda: session.ipc('subspace', '-l', 'monocle'), lambda: session.ipc('subspace', '-f', '2'),
                     lambda: session.ipc('monitor', '-n', 'desk'), lambda: client('close', 'second'),
                     lambda: session.ipc('overview', 'open'), lambda: session.ipc('overview', 'search', 'x'),
                     lambda: session.ipc('overview', 'close')):
            step()
            calls, late = [], True
            while late:  # a window that leaves the screen is hidden a moment after the command
                more = hooks.lines()
                calls += more
                stream.do('query', '-T')
                assert more, late
                for call in more:
                    kind, new, old = call['kind'], call.get('new'), call.get('old')
                    told.add((kind, new is not None, old is not None))
                    awake |= kind == 'window' and new is not None and new['keeps_awake']
                    if KINDS[kind] == kind:
                        assert old == seen[kind], (old, seen[kind])
                        seen[kind] = new
                    else:
                        key = str((new or old)['id'])
                        assert old == seen[kind].pop(key, None), (old, key)
                        if new is not None:
                            seen[kind][key] = new
                late = [(kind, seen[kind], getattr(stream, name)) for kind, name in KINDS.items() if seen[kind] != plain(getattr(stream, name))]
            last = {call['kind']: call.get('all') for call in calls}  # an earlier turn had another state
            assert last == {kind: seen[kind] for kind in last}, last
        assert awake
        assert told >= {('window', True, False), ('window', True, True), ('window', False, True), ('subspace', True, True),
                        ('monitor', True, True), ('focus', True, True), ('stack', True, True), ('overview', True, False), ('overview', True, True),
                        ('overview', False, True), ('card', True, False), ('card', False, True),
                        ('pick_place', True, False), ('tab', True, False), ('tab', True, True), ('tab', False, True), ('pick_place', False, True)}, told

        # A bad hook costs only itself: the next one of the same kind works.
        good = 'on("window", function(new) log(new.title) end)'
        wrong = []
        for name, body, want in BAD:
            line = hooks.save(f'on("window", function() {body} end)', good) - 1
            client('title', 'first', name.replace(' ', '-'))
            calls = hooks.lines()
            if calls != [name.replace(' ', '-')]:
                wrong.append(f'{name}: the next hook got {calls}')
            got = hooks.errors()
            if len(got) != 1 or "on('window'): " not in got[0] or want.replace('LINE', str(line)) not in got[0]:
                wrong.append(f'{name}: {got}')
        for code, want in REFUSED:
            hooks.save(good, code, errors=1)
            client('title', 'first', 'x' * (len(code)))
            if want not in hooks.errors()[0] or len(hooks.lines()) != 1:
                wrong.append(f'{code}: {hooks.errors()}')
        assert not wrong, '\n' + '\n'.join(wrong)

        # Too slow three times in a row: off until the next load. A good call between two slow ones starts the count again.
        hooks.save('on("window", function(new) log(new.title) if new.title:find("slow") then while true do end end end)')
        titles = ['slow1', 'slow2', 'good', 'slow3', 'slow4', 'slow5', 'never']
        for title in titles:
            client('title', 'first', title)
            assert hooks.lines() == [title] * (title != 'never'), title
        errors = hooks.errors()
        assert len(errors) == 2 and 'three times in a row' in errors[1] and 'init.lua:' in errors[1], errors
        stream.do('query', '-T')
        assert errors == stream.session['config']['errors'], stream.session

        # The windows of one change share the time: a loop costs 100 ms, not that for each window.
        client('open', 'second')
        client('open', 'third')
        hooks.save('on("window", function(new) log(new.app_id) while true do end end)')
        session.ipc('subspace', '-l', 'monocle')
        assert len(hooks.lines()) == 1 and len(hooks.errors()) == 1
        session.ipc('subspace', '-l', 'tree')
        client('close', 'third')
        client('close', 'second')

        # What a hook changes calls no hook, but the next old object has it.
        turn = ('on("window", function(new, old) log({old.fullscreen, new.fullscreen, new.title}) '
                'shale.run("node", new.id, "-t", new.fullscreen and "tiled" or "fullscreen") end)')
        hooks.save(turn)
        client('title', 'first', 'one')
        assert hooks.lines() == [[False, False, 'one']]
        client('title', 'first', 'two')
        assert hooks.lines() == [[True, True, 'two']]

        # A reload takes the old hooks away, and calls no new one for what is there.
        hooks.save('on("window", function(new) log("new") end)')
        assert hooks.lines() == []
        client('title', 'first', 'three')
        assert hooks.lines() == ['new']
        hooks.save()
        client('title', 'first', 'four')
        assert hooks.lines() == []

        # A text is cut at 200 bytes, at the start of a character: a pattern on it is quick.
        hooks.save('on("window", function(new) log(new.title) end)')
        client('title', 'first', 'x' + 'é' * 200)
        assert hooks.lines() == ['x' + 'é' * 99]

    with Session(args=['--no-hooks']) as session:
        hooks = Hooks(session)
        hooks.save('on("window", function(new) log(new.title) end)', 'shale.after(10, function() log("no") end)')
        session.client()('open', 'first')
        assert hooks.lines() == []


main()
