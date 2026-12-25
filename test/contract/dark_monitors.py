#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A monitor that is dark, by idle or by a power client, is still in use: it takes each change of its settings,
stays dark, and shows the change when it wakes."""
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, Keyboard, Session  # noqa: E402
from stream import Stream  # noqa: E402
from wire import Wire  # noqa: E402

LEFT, RIGHT = 'HEADLESS-1', 'HEADLESS-2'
CONFIG = '''config("idle.power_fade_ms", 0)
config("monitor.primary", {{"HEADLESS-2", "HEADLESS-1"}})
workspace("one", {{"HEADLESS-1"}}) workspace("two", {{"HEADLESS-2"}})
workspace("both", {{"HEADLESS-1"}}, {{"HEADLESS-2"}}) config("layout.span", true)
monitor("unknown:unknown:HEADLESS-1", {{position = {{0, 0}}, scale = {scale}{more}}})
monitor("unknown:unknown:HEADLESS-2", {{position = {{4000, 0}}}})
idle({{{{timeout_ms = {idle}, action = "off"}}}})
'''


def main():
    with Session(CONFIG.format(scale=1, idle=600000, more=''), WLR_HEADLESS_OUTPUTS='2') as session:
        init = session.path/'config/shale/init.lua'
        file = {'scale': 1, 'idle': 600000, 'more': ''}

        def monitors():
            return {m['connector']: m for m in session.state().monitors.values()}

        stream = Stream(session)
        stream.apply()

        def lit():
            return sorted(name for name, m in monitors().items() if m['awake'])

        def save(**changed):
            file.update(changed)
            init.write_text('config("animation.profile", "none")\n' + CONFIG.format(**file))
            session.signal(signal.SIGUSR1)
            assert 'monitor():' not in session.log.read_text(), session.log.read_text()[-600:]

        def sleep():
            save(idle=1)
            session.wait(lambda: lit() == [], 'the monitors to be dark')

        def wake(*names):
            save(idle=600000)
            session.wait(lambda: lit() == sorted(names), lambda: f'{names} to be lit, not {lit()}')

        def homes():
            return {w['app_id']: w['subspace']['name'] for w in session.state().listed()}

        def size(name):
            box = monitors()[name]['box']
            return box['width'], box['height']

        client = session.client()
        for app, subspace in (('a', 'one'), ('b', 'two')):
            session.ipc('subspace', '-f', subspace)
            client('open', app)
        assert homes() == {'a': 'one', 'b': 'two'} and size(LEFT) == (1280, 720), monitors()

        # Each change is there at once, but for a mode: a monitor that is off has none.
        for args, dark, awake in ((('--scale', '2'), (640, 360), (640, 360)),
                                  (('--transform', '90'), (360, 640), (360, 640)),
                                  (('--mode', '1000x800', '--transform', 'normal', '--scale', '1'), (1280, 720), (1000, 800)),
                                  (('--enabled', 'true'), (1000, 800), (1000, 800))):
            sleep()
            session.ipc('monitor', LEFT, *args)
            assert (lit(), size(LEFT)) == ([], dark), (args, monitors())
            wake(LEFT, RIGHT)
            assert size(LEFT) == awake and homes() == {'a': 'one', 'b': 'two'}, (args, monitors(), homes())
        sleep()
        save(scale=2)
        assert lit() == [] and size(LEFT) == (500, 400), monitors()
        wake(LEFT, RIGHT)
        assert size(LEFT) == (500, 400) and homes() == {'a': 'one', 'b': 'two'}, (monitors(), homes())

        # It is not a disabled monitor, which gets all fields of the file: what a command set stays.
        sleep()
        session.ipc('monitor', LEFT, '--scale', '1')
        save(more=', enabled = true')
        assert lit() == [] and size(LEFT) == (1000, 800), monitors()
        session.ipc('monitor', LEFT, '--scale', '2')

        # A dark monitor that is disabled loses its windows, and is lit when it is enabled again.
        sleep()
        session.ipc('monitor', LEFT, '--enabled', 'false')
        try:
            session.ipc('monitor', RIGHT, '--enabled', 'false')
            raise AssertionError('no monitor is left')
        except Failed as error:
            assert 'last monitor that is on' in str(error), error
        session.ipc('monitor', LEFT, '--enabled', 'true')
        assert lit() == [LEFT] and size(LEFT) == (500, 400), monitors()
        client('look', LEFT, '0', '0', '1000', '800')
        picture = session.wait(lambda: next((e for e in client.events if e.startswith('look ')), None), 'the picture')
        assert picture != f'look {LEFT} 000000', 'the monitor is black'
        wake(LEFT, RIGHT)

        # One dark monitor of two keeps its windows.
        wire = Wire(session)
        for step in ('bind o wl_output', 'bind m zwlr_output_power_manager_v1', 'm.get_output_power p o',
                     'bind monitors zwlr_output_manager_v1', 'expect monitors.head $h', 'expect monitors.head $i'):
            wire(*step.split(' '))

        def power(mode):
            wire('p.set_mode', mode)
            wire('expect', 'p.mode', mode)
        before = homes()
        power('0')
        dark, = {LEFT, RIGHT} - set(lit())
        assert dark == RIGHT and monitors()[dark]['primary'], f'{dark} sleeps: {monitors()}'  # its wl_output is the first
        session.ipc('monitor', dark, '--scale', '1.25')
        assert dark not in lit() and monitors()[dark]['scale'] == 1.25 and homes() == before, (monitors(), homes(), before)
        wire.sync()
        serial = [e for e in wire.events if e.startswith('monitors.done ')][-1].split(' ')[1]
        wire('monitors.create_configuration', 'c', serial)  # a display tool sets the scale of all monitors
        for head in ('$h', '$i'):
            wire('c.enable_head', 'head', head)
            wire('head.set_scale', '1')
        wire('c.apply')
        wire('expect', 'c.succeeded')
        assert dark not in lit() and homes() == before, (monitors(), homes(), before)
        session.ipc('monitor', dark, '--scale', '1.25')
        power('1')
        assert lit() == [LEFT, RIGHT] and monitors()[dark]['scale'] == 1.25 and homes() == before, (monitors(), homes())

        # A dark monitor is not an empty one: nobody would see the window.
        session.ipc('monitor', LEFT, '-f')
        session.ipc('workspace', '-a', 'both')

        def opens(app):
            client('open', app)
            session.wait(lambda: app in homes(), app)
            return next(w['monitor']['connector'] for w in session.state().listed() if w['app_id'] == app)
        assert opens('c') == LEFT
        power('0')
        assert opens('d') == LEFT, 'the window is on the dark monitor'
        power('1')
        assert opens('e') == RIGHT, 'the monitor is lit and empty'

        # The tool gives all monitors back when it changes one. A mirror stays one, and no place is too far away.
        def live():
            return [name for name, m in monitors().items() if m['in_use']]
        session.ipc('monitor', LEFT, '--mirror', RIGHT)
        session.ipc('monitor', LEFT, '--scale', '1.5')
        wire.sync()
        serial = [e for e in wire.events if e.startswith('monitors.done ')][-1].split(' ')[1]
        for name, x, answer in (('d', '1000001', 'failed'), ('e', '50', 'succeeded')):
            wire('monitors.create_configuration', name, serial)
            for head in ('$h', '$i'):
                wire(f'{name}.enable_head', name + head[1], head)
                wire(f'{name}{head[1]}.set_position', x, '0')
            wire(f'{name}.apply')
            wire('expect', f'{name}.{answer}')
        assert live() == [RIGHT], monitors()

        # Its source is unplugged while both are dark: it is a monitor, and lit when it wakes.
        sleep()
        session.signal(signal.SIGHUP)
        session.wait(lambda: live() == [LEFT], lambda: f'{LEFT} to be the monitor: {monitors()}')
        wake(LEFT)


def by_command():
    """A key turns the monitors off now, and the next input wakes them. The end of the same key press does not."""
    key, other, shift = 67, 68, 42
    config = CONFIG.format(scale=1, idle=600000, more='') + '''
bind("F9", "shalec monitor all --awake false")
bind("F10", "shalec monitor HEADLESS-1 --awake false")
'''
    with Session(config, WLR_HEADLESS_OUTPUTS='3') as session:
        press, client = Keyboard(session), session.client()
        session.ipc('monitor', 'HEADLESS-3', '--enabled', 'false')

        def lit():
            return sorted(m['connector'] for m in session.state().monitors.values() if m['awake'])

        def refused(why, *args):
            try:
                session.ipc('monitor', *args)
            except Failed as error:
                assert why in str(error), error
            else:
                raise AssertionError(f'{args} is not refused')
        # A window that keeps the session awake keeps no monitor lit against a command, and stops with its monitor.
        client('open', 'film')
        client('inhibit', 'film')
        for down, dark in (key, [LEFT, RIGHT]), (other, [LEFT]):
            press(f'key {down} 1')
            assert lit() == sorted({LEFT, RIGHT} - {*dark}), lit()
            press(f'key {down} 0')
            assert lit() == sorted({LEFT, RIGHT} - {*dark}), 'the release of the key wakes the monitors'
            press(f'key {shift} 1')
            assert lit() == [LEFT, RIGHT], 'a key does not wake the monitors'
            press(f'key {shift} 0')
        session.ipc('monitor', 'all', '--awake', 'false')
        client('open', 'later')  # a program is no input
        assert lit() == [], lit()
        session.ipc('monitor', RIGHT, '--awake', 'true')
        assert lit() == [RIGHT], lit()
        session.ipc('monitor', '--awake', 'false')
        session.ipc('monitor', 'all', '--awake', 'true')
        assert lit() == [LEFT, RIGHT], lit()
        refused('--awake requires true or false', 'all', '--awake', 'off')
        refused("'all' goes only with --awake", 'all', '--scale', '2')
        refused("'all' goes only with --awake", 'all', '--awake', 'false', '--focus')
        refused('HEADLESS-3 is not enabled', 'HEADLESS-3', '--awake', 'true')
        refused('no such monitor', 'nothing', '--awake', 'true')
        press.close()


main()
by_command()
