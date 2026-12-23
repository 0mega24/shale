#!/usr/bin/env python3
"""A screen that is dark, by idle or by a power client, is still in use: it takes each change of its settings,
stays dark, and shows the change when it wakes (shale-abk6.32)."""
import os
import signal
import subprocess
import sys
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, Session  # noqa: E402

LEFT, RIGHT = 'HEADLESS-1', 'HEADLESS-2'
CONFIG = '''config("idle.power_fade_duration_ms", 0)
monitor("unknown:unknown:HEADLESS-1", {{desktop = {{"one"}}, pos = {{0, 0}}, scale = {scale}{more}}})
monitor("unknown:unknown:HEADLESS-2", {{desktop = {{"two"}}, pos = {{4000, 0}}}})
idle({{{{timeout_ms = {idle}, action = "off"}}}})
'''


def main():
    with Session(CONFIG.format(scale=1, idle=600000, more=''), WLR_HEADLESS_OUTPUTS='2') as session:
        init = session.path/'config/shale/init.lua'
        file = {'scale': 1, 'idle': 600000, 'more': ''}

        def screens():
            return {m['connector']: m for m in session.query('-M', '--json')}

        def lit():
            return [name for name, m in sorted(screens().items()) if m['enabled']]

        def save(**changed):
            file.update(changed)
            init.write_text('config("animation.profile", "none")\n' + CONFIG.format(**file))
            session.signal(signal.SIGUSR1)
            assert 'monitor():' not in session.log.read_text(), session.log.read_text()[-600:]

        def sleep():
            save(idle=1)
            session.wait(lambda: lit() == [], 'the screens to be dark')

        def wake(*names):
            save(idle=600000)
            session.wait(lambda: lit() == sorted(names), lambda: f'{names} to be lit, not {lit()}')

        def homes():
            return {w['app_id']: w['desktop']['name'] for w in session.query('--windows')}

        def size(name):
            box = screens()[name]['rectangle']
            return box['width'], box['height']

        client = session.client()
        for app, desktop in (('a', 'one'), ('b', 'two')):
            session.ipc('desktop', '-f', desktop)
            client('open', app)
        assert homes() == {'a': 'one', 'b': 'two'} and size(LEFT) == (1280, 720), screens()

        # Each change is there at once, but for a mode: a screen that is off has none.
        for args, dark, awake in ((('--scale', '2'), (640, 360), (640, 360)),
                                  (('--transform', '90'), (360, 640), (360, 640)),
                                  (('--mode', '1000x800', '--transform', 'normal', '--scale', '1'), (1280, 720), (1000, 800)),
                                  (('--enabled', 'true'), (1000, 800), (1000, 800))):
            sleep()
            session.ipc('monitor', LEFT, *args)
            assert (lit(), size(LEFT)) == ([], dark), (args, screens())
            wake(LEFT, RIGHT)
            assert size(LEFT) == awake and homes() == {'a': 'one', 'b': 'two'}, (args, screens(), homes())
        sleep()
        save(scale=2)
        assert lit() == [] and size(LEFT) == (500, 400), screens()
        wake(LEFT, RIGHT)
        assert size(LEFT) == (500, 400) and homes() == {'a': 'one', 'b': 'two'}, (screens(), homes())

        # It is not a disabled screen, which gets all fields of the file: what a command set stays.
        sleep()
        session.ipc('monitor', LEFT, '--scale', '1')
        save(more=', enabled = true')
        assert lit() == [] and size(LEFT) == (1000, 800), screens()
        session.ipc('monitor', LEFT, '--scale', '2')

        # A dark screen that is disabled loses its windows, and is lit when it is enabled again.
        sleep()
        session.ipc('monitor', LEFT, '--enabled', 'false')
        try:
            session.ipc('monitor', RIGHT, '--enabled', 'false')
            raise AssertionError('no screen is left')
        except Failed as error:
            assert 'last enabled output' in str(error), error
        session.ipc('monitor', LEFT, '--enabled', 'true')
        assert lit() == [LEFT] and size(LEFT) == (500, 400), screens()
        client('look', LEFT, '0', '0', '1000', '800')
        picture = session.wait(lambda: next((e for e in client.events if e.startswith('look ')), None), 'the picture')
        assert picture != f'look {LEFT} 000000', 'the screen is black'
        wake(LEFT, RIGHT)

        # One dark screen of two keeps its windows.
        power = subprocess.Popen([os.environ['DESKTOP_PROTOCOL_CLIENT_BIN']], env=session.env, stdin=subprocess.PIPE,
                                 stdout=subprocess.PIPE, text=True)
        session.clients.append(SimpleNamespace(process=power))

        def tell(command):
            print(command, file=power.stdin, flush=True)
            while (line := power.stdout.readline()) != f'done {command}\n':
                assert line, f'the client ended at {command}'
        while power.stdout.readline() != 'ready\n':
            assert power.poll() is None, 'the client does not start'
        before = homes()
        tell('off')
        dark, = {LEFT, RIGHT} - set(lit())
        session.ipc('monitor', dark, '--scale', '1.25')
        assert dark not in lit() and screens()[dark]['scale'] == 1.25 and homes() == before, (screens(), homes(), before)
        tell('output-scale')  # a display tool sets the mode, place and scale of all screens
        assert dark not in lit() and homes() == before, (screens(), homes(), before)
        session.ipc('monitor', dark, '--scale', '1.25')
        tell('on')
        assert lit() == [LEFT, RIGHT] and screens()[dark]['scale'] == 1.25 and homes() == before, (screens(), homes())


main()
