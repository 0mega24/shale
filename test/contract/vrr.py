#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The variable refresh rate of a monitor. HEADLESS-1 has one, by test/support/fake_vrr.c, and HEADLESS-2 has none.
What the shim cannot show is the rate itself: that needs a real monitor."""
import os
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, Session  # noqa: E402
from stream import Stream  # noqa: E402
from wire import Wire  # noqa: E402

LEFT, RIGHT = 'HEADLESS-1', 'HEADLESS-2'
STAYS = ('a tiled window', 'it is tiled again', 'one of the other monitor hangs over')
CONFIG = '''monitor("unknown:unknown:HEADLESS-1", {{position = {{0, 0}}{fields}}})
monitor("unknown:unknown:HEADLESS-2", {{position = {{1280, 0}}{right}}})
workspace("one", {{"HEADLESS-1"}}) workspace("other", {{"HEADLESS-1"}}) workspace("two", {{"HEADLESS-2"}})
'''


class Monitors:
    def __init__(self, session, log, refuse):
        self.session, self.log, self.refuse = session, log, refuse
        self.stream = Stream(session)
        self.stream.apply()
        session.watch(self.stream.socket, self.stream.catch_up)

    def now(self, name=LEFT):
        self.stream.do('query', '-T')
        return next(m for m in self.stream.monitors.values() if m['connector'] == name)['vrr']

    def lines(self):
        """What the first monitor did since the last call. Two clients draw first, so the frame of a change is done."""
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


def fullscreen(monitors, client):
    """'fullscreen' is on only while a fullscreen window is on that monitor. Each step and whether it is on then."""
    session = monitors.session
    ids = {w['app_id']: w['id'] for w in session.state().listed()}

    def node(app, *args):
        session.ipc('node', ids[app], *args)
    monitors.set('fullscreen')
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
            ('it hides', lambda: node('a', '-g', 'minimized=on'), False),
            ('it shows', lambda: node('a', '-g', 'minimized=off'), True),
            ('it goes to the other monitor', lambda: node('a', '-w', 'two'), False),
            ('it comes back', lambda: node('a', '-w', 'one'), True),
            ('it is tiled again', lambda: node('a', '-t', 'tiled'), False),
            ('one of the other monitor hangs over', lambda: (
                node('b', '-t', 'floating'), node('b', '-t', 'fullscreen'),
                session.ipc('monitor', RIGHT, '--position', '1000,0')), False)):
        step()
        try:
            session.wait(lambda: monitors.now()['active'] == want, name)
            if name in STAYS:  # nothing tells that it stays off, so two frames do
                monitors.draw()
                assert not monitors.now()['active']
        except AssertionError:
            wrong.append(name)
    session.ipc('monitor', RIGHT, '--position', '1280,0')
    node('b', '-t', 'tiled')
    assert not wrong, '\n' + '\n'.join(wrong)


def tearing(folder):
    """A frame of a fullscreen game that asks for it comes in the middle of a refresh. Refused, it comes as always."""
    log, refuse = folder/'tears.log', folder/'tears.refuse'
    log.write_text('')
    refuse.write_text('')
    with Session(CONFIG.format(fields='', right=''), WLR_HEADLESS_OUTPUTS='2', VRR_MONITORS=LEFT, VRR_LOG=str(log), TEARS='1',
                 VRR_REFUSE=str(refuse), LD_PRELOAD=os.environ['FAKE_VRR_SO']) as session:
        wire = Wire(session)

        def do(steps):
            for step in steps.split('; '):
                if step[:4] == 'ipc ':
                    session.ipc(*step[4:].split())
                else:
                    wire(*step.split())

        def lines():
            """What a frame of the window does, after the frames of the change before it."""
            for _ in range(3):
                log.write_text('')
                do('a.frame done; a.damage 0 0 9 9; a.commit; expect done.done *')
            return {line.split(' ', 1)[1] for line in log.read_text().splitlines()}
        both, plain = {'test tears same ok', 'commit tears same ok'}, {'commit same ok'}
        do('window a 1280 720; bind m wp_tearing_control_manager_v1; m.get_tearing_control t a; t.set_presentation_hint 1; a.commit')
        for what, steps, refused, want in (
                ('not set', 'a.top.set_fullscreen null; a.commit', '', plain),
                ('set', 'ipc config render.allow_tearing true', '', both),
                ('refused in the test', 'a.commit', 'tears', {'test tears same refused', 'commit same ok'}),
                ('refused in the commit', 'a.commit', 'tears-commit', {'test tears same ok', 'commit tears same refused', 'commit same ok'}),
                ('under the Overview', 'ipc overview open', '', plain),
                ('without the Overview', 'ipc overview close', '', both),
                ('it does not ask', 't.set_presentation_hint 0; a.commit', '', plain),
                ('it asks again', 't.set_presentation_hint 1; a.commit', '', both),
                ('not fullscreen', 'a.top.unset_fullscreen; a.commit', '', plain)):
            refuse.write_text(refused)
            do(steps)
            session.wait(lambda want=want: lines() == want, lambda what=what, want=want: f'tearing, {what}: {want}, not {lines()}')
        wire.close()


def main():
    tearing(Path(os.environ['TMPDIR']))
    folder = Path(os.environ['TMPDIR'])
    log, refuse = folder/'vrr.log', folder/'refuse'
    log.write_text('')
    refuse.write_text('')
    with Session(CONFIG.format(fields='', right=''), WLR_HEADLESS_OUTPUTS='2', VRR_MONITORS=LEFT, VRR_LOG=str(log),
                 VRR_REFUSE=str(refuse), LD_PRELOAD=os.environ['FAKE_VRR_SO']) as session:
        monitors = Monitors(session, log, refuse)
        client = monitors.client = session.client()
        for app, subspace in (('b', 'two'), ('a', 'one')):
            session.ipc('subspace', '-f', subspace)
            client('open', app)
        off = {'supported': True, 'setting': 'off', 'active': False}
        on = {'supported': True, 'setting': 'on', 'active': True}

        # Off until somebody wants it, and then one change goes with a frame. No change of the wish: nothing more.
        assert monitors.now() == off and monitors.changes() == []
        monitors.set('on')
        session.wait(lambda: monitors.now() == on, 'the change, while nothing else draws')
        assert monitors.changes() == ['test on ok', 'commit on ok']
        before = session.query('--perf')['monitors'][LEFT]['frames_rendered']
        monitors.set('on')
        lines = monitors.lines()
        drawn = session.query('--perf')['monitors'][LEFT]['frames_rendered'] - before
        assert lines == ['commit same ok'] * drawn and drawn <= 3, (lines, drawn)
        monitors.set('off')
        assert monitors.changes() == ['test off ok', 'commit off ok'] and monitors.now() == off

        # A monitor without it says so, and keeps what it has.
        for value in ('on', 'fullscreen'):
            try:
                session.ipc('monitor', RIGHT, '--scale', '2', '--vrr', value)
                raise AssertionError(f'{value} on a monitor without support')
            except Failed as error:
                assert 'no variable refresh rate' in str(error), error
        monitors.set('off', RIGHT)
        assert monitors.now(RIGHT) == {'supported': False, 'setting': 'off', 'active': False}
        assert {m['scale'] for m in session.state().monitors.values()} == {1}

        fullscreen(monitors, client)
        monitors.set('off')
        monitors.changes()

        # Refused in the test, or only in the commit: the frame comes without it, one line in the log, one try.
        for way, tried in (('on', ['test on refused']), ('commit', ['test on ok', 'commit on refused'])):
            refuse.write_text(way)
            told = session.log.read_text().count('rejected a variable refresh rate')
            monitors.set('on')
            assert monitors.changes() == tried and monitors.changes() == [], way
            assert monitors.now() == {**on, 'active': False}
            assert session.log.read_text().count('rejected a variable refresh rate') == told + 1
            refuse.write_text('')
            assert monitors.changes() == []  # no new try, until the setting or the mode changes
            monitors.set('on')
            assert monitors.changes() == ['test on ok', 'commit on ok']
            monitors.set('off')
            monitors.changes()
        # Another try comes with the next fullscreen window, and with another mode.
        window = next(w['id'] for w in session.state().listed() if w['app_id'] == 'a')
        refuse.write_text('on')
        monitors.set('fullscreen')
        for state, want in (('fullscreen', ['test on refused']), ('tiled', []), ('fullscreen', ['test on ok', 'commit on ok']),
                            ('tiled', ['test off ok', 'commit off ok'])):
            session.ipc('node', window, '-t', state)
            assert monitors.changes() == want, state
            refuse.write_text('')
        refuse.write_text('on')
        monitors.set('on')
        monitors.changes()
        refuse.write_text('')
        session.ipc('monitor', LEFT, '--mode', '1000x800')
        assert monitors.changes() == ['test on ok', 'commit on ok'] and monitors.now() == on

        # A mode that does not go with it: the mode comes without it, and the next frame gets it back.
        refuse.write_text('mode')
        session.ipc('monitor', LEFT, '--mode', '1280x720')
        assert monitors.changes() == ['test off ok', 'commit off ok', 'test on ok', 'commit on ok'] and monitors.now() == on
        assert next(m for m in session.state().monitors.values() if m['connector'] == LEFT)['box']['width'] == 1280
        refuse.write_text('')

        # A dark monitor takes the setting and has it when it wakes.
        wire = Wire(session)
        for step in ('bind o wl_output', 'bind m zwlr_output_power_manager_v1', 'm.get_output_power p o'):
            wire(*step.split(' '))
        power = {True: '1', False: '0'}
        for lit in (False, True):
            wire('p.set_mode', power[lit])
            wire('expect', 'p.mode', power[lit])
            if not lit:
                monitors.set('off')
        monitors.draw()
        assert monitors.now() == off
        # A mode that does not go with it waits for the wake, and is not lost there either.
        monitors.set('on')
        monitors.draw()
        for lit in (False, True):
            wire('p.set_mode', power[lit])
            wire('expect', 'p.mode', power[lit])
            if not lit:
                refuse.write_text('mode')
                session.ipc('monitor', LEFT, '--mode', '1000x800')
        monitors.draw()
        refuse.write_text('')
        assert next(m for m in session.state().monitors.values() if m['connector'] == LEFT)['box']['width'] == 1000
        assert monitors.now() == on
        monitors.set('off')
        session.ipc('monitor', LEFT, '--mode', '1280x720')

        # A display tool sends the state of all monitors back. Only a value that it changes is a setting.
        for step in ('bind monitors zwlr_output_manager_v1', 'expect monitors.head $i', 'expect monitors.head $h', 'expect $h.name HEADLESS-1'):
            wire(*step.split(' '))

        def newest():
            wire.sync()
            for event in wire.events:
                configure.serial = event.split(' ')[1] if event.startswith('monitors.done ') else configure.serial

        def configure(send, *requests, head='$h', answer='succeeded'):
            newest()
            configure.count += 1
            c, h = f'c{configure.count}', f'head{configure.count}'
            wire('monitors.create_configuration', c, configure.serial)
            wire(f'{c}.enable_head', h, head)
            for request in requests:
                wire(f'{h}.{request.split(" ")[0]}', *request.split(' ')[1:])
            wire(f'{c}.{send}')
            newest()
            wire('expect', f'{c}.{answer}')
            monitors.draw()
        configure.count, configure.serial = 0, None
        monitors.set('fullscreen')
        # The rate goes off with a later frame, and that makes a serial from before it old
        session.wait(lambda: not monitors.now()['active'], 'the rate to go off')
        configure('apply', 'set_scale 2')
        assert monitors.now() == {**off, 'setting': 'fullscreen'}
        configure('test', 'set_adaptive_sync 1')
        assert monitors.now() == {**off, 'setting': 'fullscreen'}
        configure('apply', 'set_scale 1', 'set_adaptive_sync 1')
        assert monitors.now() == on
        wire('expect', '$h.adaptive_sync', '1')
        configure('apply', 'set_adaptive_sync 0')
        assert monitors.now() == off
        wire('expect', '$h.adaptive_sync', '0')
        # Without support a test says so, and a scale in the same configuration still comes.
        configure('test', 'set_adaptive_sync 1', head='$i', answer='failed')
        configure('apply', 'set_adaptive_sync 1', 'set_scale 2', head='$i')
        assert monitors.now(RIGHT) == {'supported': False, 'setting': 'off', 'active': False}
        assert next(m for m in session.state().monitors.values() if m['connector'] == RIGHT)['scale'] == 2
        session.ipc('monitor', RIGHT, '--scale', '1')

        # The config: a field as each other one. A monitor without it gets a line in the log, and no error.
        assert monitors.save(', vrr = "on"', ', vrr = "on"') == []
        monitors.draw()
        assert monitors.now() == on and monitors.now(RIGHT) == {'supported': False, 'setting': 'on', 'active': False}
        assert f'{RIGHT} has no variable refresh rate' in session.log.read_text()
        assert monitors.save() == []
        monitors.draw()
        assert monitors.now() == off and monitors.now(RIGHT)['setting'] == 'off'

        # A mirror has it only with "on". The stream has no monitor for it, so the log says it.
        session.ipc('node', window, '-t', 'fullscreen')
        monitors.set('fullscreen')
        monitors.draw()
        assert monitors.now()['active']
        log.write_text('')
        session.ipc('monitor', LEFT, '--mirror', RIGHT)
        client('draw', 'b')
        while 'commit off ok' not in log.read_text():  # the time limit of the test ends it
            pass
        session.ipc('monitor', LEFT, '--vrr', 'on')
        while 'commit on ok' not in log.read_text():
            pass
        assert [m['connector'] for m in session.state().monitors.values() if m['in_use']] == [RIGHT]  # still a mirror


main()
