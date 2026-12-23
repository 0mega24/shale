#!/usr/bin/env python3
"""on() calls a Lua function after a change. The function gets the objects of the event stream. One that loops, fails
or would block costs only itself, and what a hook changes calls no hook."""
import json
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

KINDS = {'screen': 'screens', 'workspace': 'workspaces', 'section': 'sections', 'window': 'windows',
         'focus': 'focus', 'session': 'session', 'card': 'cards', 'overview': 'overview'}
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
        return json.loads(self.session.ipc('wm', '-d'))['config_errors']

    def lines(self):
        """What the hooks logged since the last call. A second command comes after the end of the turn."""
        self.session.ipc('query', '-M')
        self.session.ipc('query', '-M')
        lines = [json.loads(line) for line in self.log.read_text().splitlines()]
        self.log.write_text('')
        return lines


def main():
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
        told = set()
        for step in (lambda: client('open', 'second'), lambda: client('title', 'second', 'a"new\\title'),
                     lambda: session.ipc('desktop', '-l', 'monocle'), lambda: session.ipc('monitor', '-a', '2'),
                     lambda: session.ipc('desktop', '-f', '2'),
                     lambda: session.ipc('monitor', '-n', 'desk'), lambda: client('close', 'second'),
                     lambda: session.ipc('overview', 'open'), lambda: session.ipc('overview', 'search', 'x'),
                     lambda: session.ipc('overview', 'close')):
            step()
            calls = hooks.lines()
            stream.do('query', '-M')
            assert calls
            for call in calls:
                kind, new, old = call['kind'], call.get('new'), call.get('old')
                told.add((kind, new is not None, old is not None))
                if kind in ('focus', 'session', 'overview'):
                    assert old == seen[kind], (old, seen[kind])
                    seen[kind] = new
                else:
                    key = str((new or old)['id'])
                    assert old == seen[kind].pop(key, None), (old, key)
                    if new is not None:
                        seen[kind][key] = new
            for kind, name in KINDS.items():
                assert seen[kind] == plain(getattr(stream, name)), (kind, seen[kind], getattr(stream, name))
            last = {call['kind']: call.get('all') for call in calls}  # an earlier turn had another state
            assert last == {kind: seen[kind] for kind in last}, last
        assert told >= {('window', True, False), ('window', True, True), ('window', False, True), ('section', True, True),
                        ('screen', True, True), ('focus', True, True), ('overview', True, False), ('overview', True, True),
                        ('overview', False, True), ('card', True, False), ('card', False, True)}, told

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
        stream.do('query', '-M')
        assert errors == stream.session['config']['errors'], stream.session

        # The windows of one change share the time: a loop costs 100 ms, not that for each window.
        client('open', 'second')
        client('open', 'third')
        hooks.save('on("window", function(new) log(new.app_id) while true do end end)')
        session.ipc('desktop', '-l', 'monocle')
        assert len(hooks.lines()) == 1 and len(hooks.errors()) == 1
        session.ipc('desktop', '-l', 'tiled')
        client('close', 'third')
        client('close', 'second')

        # wm -r in a hook takes no hook away.
        hooks.save('on("window", function() log(1) shale.run("wm", "-r") log(2) end)')
        for title in 'ab':
            client('title', 'first', title)
            assert hooks.lines() == [1, 2]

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
        hooks.save('on("window", function(new) log(new.title) end)')
        session.client()('open', 'first')
        assert hooks.lines() == []


main()
