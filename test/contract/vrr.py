#!/usr/bin/env python3
"""The variable refresh rate of a screen (shale-m0e). HEADLESS-1 has one, by test/support/fake_vrr.c, and HEADLESS-2 has none.
What the shim cannot show is the rate itself: that needs a real screen."""
import json
import os
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, Session  # noqa: E402
from stream import Stream  # noqa: E402
from wire import Wire  # noqa: E402

LEFT, RIGHT = 'HEADLESS-1', 'HEADLESS-2'
STAYS = ('a tiled window', 'it is tiled again', 'one of the other screen hangs over')
CONFIG = '''monitor("unknown:unknown:HEADLESS-1", {{pos = {{0, 0}}{fields}}})
monitor("unknown:unknown:HEADLESS-2", {{pos = {{1280, 0}}{right}}})
workspace("one", {{"HEADLESS-1"}}) workspace("other", {{"HEADLESS-1"}}) workspace("two", {{"HEADLESS-2"}})
'''


class Screens:
    def __init__(self, session, log, refuse):
        self.session, self.log, self.refuse = session, log, refuse
        self.stream = Stream(session)
        self.stream.apply()
        session.watch(self.stream.socket, self.stream.catch_up)

    def now(self, name=LEFT):
        """What the query says, and the stream too."""
        asked = json.loads(self.stream.do('query', '-M', '--json')['output'])
        asked = next(m for m in asked if m['connector'] == name)['vrr']
        assert asked == next(s for s in self.stream.screens.values() if s['connector'] == name)['vrr'], self.stream.screens
        return asked

    def lines(self):
        """What the first screen did since the last call. Two clients draw first, so the frame of a change is done."""
        self.draw()
        lines = self.log.read_text().splitlines()
        self.log.write_text('')
        return [line.split(' ', 1)[1] for line in lines]

    def draw(self):
        for _ in range(2):
            self.client('draw', 'a')
            self.session.wait(lambda: self.client.take('frame a'), 'a frame')

    def changes(self):
        return [line for line in self.lines() if 'same' not in line]

    def set(self, value, name=LEFT):
        self.session.ipc('monitor', name, '--vrr', value)

    def save(self, fields='', right=''):
        (self.session.path/'config/shale/init.lua').write_text(
            'config("animation.profile", "none")\n' + CONFIG.format(fields=fields, right=right))
        self.session.signal(signal.SIGUSR1)
        return self.session.query('--perf') and self.stream.session['config']['errors']


def fullscreen(screens, client):
    """'fullscreen' is on only while a fullscreen window is on that screen. Each step and whether it is on then."""
    session = screens.session
    ids = {w['app_id']: w['id'] for w in session.query('--windows')}

    def node(app, *args):
        session.ipc('node', ids[app], *args)
    screens.set('fullscreen')
    wrong = []
    for name, step, want in (
            ('a tiled window', lambda: None, False),
            ('it is fullscreen', lambda: node('a', '-t', 'fullscreen'), True),
            ('the Overview is open', lambda: session.ipc('overview', 'open'), False),
            ('the Overview is closed', lambda: session.ipc('overview', 'close'), True),
            ('the lock', lambda: (client('lock'), session.wait(lambda: client.take('locked'), 'the lock')), False),
            ('unlocked', lambda: client('unlock'), True),
            ('it is zoomed', lambda: (session.ipc('config', 'zoom.max', '2'), session.ipc('monitor', LEFT, '--zoom', '2')), True),
            ('another subspace', lambda: session.ipc('subspace', '-f', 'other'), False),
            ('back', lambda: session.ipc('subspace', '-f', 'one'), True),
            ('no zoom any more', lambda: session.ipc('monitor', LEFT, '--zoom', 'off'), True),
            ('it hides', lambda: node('a', '-g', 'hidden=on'), False),
            ('it shows', lambda: node('a', '-g', 'hidden=off'), True),
            ('it goes to the other screen', lambda: node('a', '-w', 'two'), False),
            ('it comes back', lambda: node('a', '-w', 'one'), True),
            ('it is tiled again', lambda: node('a', '-t', 'tiled'), False),
            ('one of the other screen hangs over', lambda: (
                node('b', '-t', 'floating'), node('b', '-t', 'fullscreen'),
                session.ipc('monitor', RIGHT, '--pos', '1000,0')), False)):
        step()
        try:
            session.wait(lambda: screens.now()['active'] == want, name)
            if name in STAYS:  # nothing tells that it stays off, so two frames do
                screens.draw()
                assert not screens.now()['active']
        except AssertionError:
            wrong.append(name)
    session.ipc('monitor', RIGHT, '--pos', '1280,0')
    node('b', '-t', 'tiled')
    assert not wrong, '\n' + '\n'.join(wrong)


def main():
    folder = Path(os.environ['TMPDIR'])
    log, refuse = folder/'vrr.log', folder/'refuse'
    log.write_text('')
    refuse.write_text('')
    with Session(CONFIG.format(fields='', right=''), WLR_HEADLESS_OUTPUTS='2', VRR_MONITORS=LEFT, VRR_LOG=str(log),
                 VRR_REFUSE=str(refuse), LD_PRELOAD=os.environ['FAKE_VRR_SO']) as session:
        screens = Screens(session, log, refuse)
        client = screens.client = session.client()
        for app, subspace in (('b', 'two'), ('a', 'one')):
            session.ipc('subspace', '-f', subspace)
            client('open', app)
        off = {'supported': True, 'setting': 'off', 'active': False}
        on = {'supported': True, 'setting': 'on', 'active': True}

        # Off until somebody wants it, and then one change goes with a frame. No change of the wish: nothing more.
        assert screens.now() == off and screens.changes() == []
        screens.set('on')
        session.wait(lambda: screens.now() == on, 'the change, while nothing else draws')
        assert screens.changes() == ['test on ok', 'commit on ok']
        before = session.query('--perf')['screens'][LEFT]['frames_rendered']
        screens.set('on')
        lines = screens.lines()
        drawn = session.query('--perf')['screens'][LEFT]['frames_rendered'] - before
        assert lines == ['commit same ok'] * drawn and drawn <= 3, (lines, drawn)
        screens.set('off')
        assert screens.changes() == ['test off ok', 'commit off ok'] and screens.now() == off

        # A screen without it says so, and keeps what it has.
        for value in ('on', 'fullscreen'):
            try:
                session.ipc('monitor', RIGHT, '--scale', '2', '--vrr', value)
                raise AssertionError(f'{value} on a screen without support')
            except Failed as error:
                assert 'no variable refresh rate' in str(error), error
        screens.set('off', RIGHT)
        assert screens.now(RIGHT) == {'supported': False, 'setting': 'off', 'active': False}
        assert {m['scale'] for m in session.query('-M', '--json')} == {1}

        fullscreen(screens, client)
        screens.set('off')
        screens.changes()

        # Refused in the test, or only in the commit: the frame comes without it, one line in the log, one try.
        for way, tried in (('on', ['test on refused']), ('commit', ['test on ok', 'commit on refused'])):
            refuse.write_text(way)
            told = session.log.read_text().count('refuses a variable refresh rate')
            screens.set('on')
            assert screens.changes() == tried and screens.changes() == [], way
            assert screens.now() == {**on, 'active': False}
            assert session.log.read_text().count('refuses a variable refresh rate') == told + 1
            refuse.write_text('')
            assert screens.changes() == []  # no new try, until the setting or the mode changes
            screens.set('on')
            assert screens.changes() == ['test on ok', 'commit on ok']
            screens.set('off')
            screens.changes()
        # Another try comes with the next fullscreen window, and with another mode.
        window = next(w['id'] for w in session.query('--windows') if w['app_id'] == 'a')
        refuse.write_text('on')
        screens.set('fullscreen')
        for state, want in (('fullscreen', ['test on refused']), ('tiled', []), ('fullscreen', ['test on ok', 'commit on ok']),
                            ('tiled', ['test off ok', 'commit off ok'])):
            session.ipc('node', window, '-t', state)
            assert screens.changes() == want, state
            refuse.write_text('')
        refuse.write_text('on')
        screens.set('on')
        screens.changes()
        refuse.write_text('')
        session.ipc('monitor', LEFT, '--mode', '1000x800')
        assert screens.changes() == ['test on ok', 'commit on ok'] and screens.now() == on

        # A mode that does not go with it: the mode comes without it, and the next frame gets it back.
        refuse.write_text('mode')
        session.ipc('monitor', LEFT, '--mode', '1280x720')
        assert screens.changes() == ['test off ok', 'commit off ok', 'test on ok', 'commit on ok'] and screens.now() == on
        assert next(m for m in session.query('-M', '--json') if m['connector'] == LEFT)['rectangle']['width'] == 1280
        refuse.write_text('')

        # A dark screen takes the setting and has it when it wakes.
        wire = Wire(session)
        for step in ('bind o wl_output', 'bind m zwlr_output_power_manager_v1', 'm.get_output_power p o'):
            wire(*step.split(' '))
        power = {True: '1', False: '0'}
        for lit in (False, True):
            wire('p.set_mode', power[lit])
            wire('expect', 'p.mode', power[lit])
            if not lit:
                screens.set('off')
        screens.draw()
        assert screens.now() == off
        # A mode that does not go with it waits for the wake, and is not lost there either.
        screens.set('on')
        screens.draw()
        for lit in (False, True):
            wire('p.set_mode', power[lit])
            wire('expect', 'p.mode', power[lit])
            if not lit:
                refuse.write_text('mode')
                session.ipc('monitor', LEFT, '--mode', '1000x800')
        screens.draw()
        refuse.write_text('')
        assert next(m for m in session.query('-M', '--json') if m['connector'] == LEFT)['rectangle']['width'] == 1000
        assert screens.now() == on
        screens.set('off')
        session.ipc('monitor', LEFT, '--mode', '1280x720')

        # A display tool sends the state of all screens back. Only a value that it changes is a setting.
        for step in ('bind screens zwlr_output_manager_v1', 'expect screens.head $i', 'expect screens.head $h', 'expect $h.name HEADLESS-1'):
            wire(*step.split(' '))

        def newest():
            wire.sync()
            for event in wire.events:
                configure.serial = event.split(' ')[1] if event.startswith('screens.done ') else configure.serial

        def configure(send, *requests, head='$h', answer='succeeded'):
            newest()
            configure.count += 1
            c, h = f'c{configure.count}', f'head{configure.count}'
            wire('screens.create_configuration', c, configure.serial)
            wire(f'{c}.enable_head', h, head)
            for request in requests:
                wire(f'{h}.{request.split(" ")[0]}', *request.split(' ')[1:])
            wire(f'{c}.{send}')
            newest()
            wire('expect', f'{c}.{answer}')
            screens.draw()
        configure.count, configure.serial = 0, None
        screens.set('fullscreen')
        configure('apply', 'set_scale 2')
        assert screens.now() == {**off, 'setting': 'fullscreen'}
        configure('test', 'set_adaptive_sync 1')
        assert screens.now() == {**off, 'setting': 'fullscreen'}
        configure('apply', 'set_scale 1', 'set_adaptive_sync 1')
        assert screens.now() == on
        wire('expect', '$h.adaptive_sync', '1')
        configure('apply', 'set_adaptive_sync 0')
        assert screens.now() == off
        wire('expect', '$h.adaptive_sync', '0')
        # Without support a test says so, and a scale in the same configuration still comes.
        configure('test', 'set_adaptive_sync 1', head='$i', answer='failed')
        configure('apply', 'set_adaptive_sync 1', 'set_scale 2', head='$i')
        assert screens.now(RIGHT) == {'supported': False, 'setting': 'off', 'active': False}
        assert next(m for m in session.query('-M', '--json') if m['connector'] == RIGHT)['scale'] == 2
        session.ipc('monitor', RIGHT, '--scale', '1')

        # The config: a field as each other one. A screen without it gets a line in the log, and no error.
        assert screens.save(', vrr = "on"', ', vrr = "on"') == []
        screens.draw()
        assert screens.now() == on and screens.now(RIGHT) == {'supported': False, 'setting': 'on', 'active': False}
        assert f'{RIGHT} has no variable refresh rate' in session.log.read_text()
        assert screens.save() == []
        screens.draw()
        assert screens.now() == off and screens.now(RIGHT)['setting'] == 'off'

        # A mirror has it only with "on".
        session.ipc('node', window, '-t', 'fullscreen')
        screens.set('fullscreen')
        screens.draw()
        assert screens.now()['active']
        session.ipc('monitor', LEFT, '--mirror', RIGHT)
        client('draw', 'b')

        def mirror():
            return next(m for m in session.query('-M', '--json') if m['connector'] == LEFT)['vrr']
        while mirror()['active']:  # the time limit of the test ends it
            pass
        session.ipc('monitor', LEFT, '--vrr', 'on')
        while not mirror()['active']:
            pass


main()
