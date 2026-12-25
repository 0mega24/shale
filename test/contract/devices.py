#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The input devices as a shell and a user see them: in the event stream, by command and by the settings of input()."""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed  # noqa: E402
from stage import Stage  # noqa: E402
from stream import Stream  # noqa: E402

US, DE, FR = 'English (US)', 'German', 'French'
CAPS, NUM = 2, 16


class Devices(Stage):
    def __enter__(self):
        super().__enter__()
        self.stream = Stream(self)
        self.stream.apply()
        self.watch(self.stream.socket, self.stream.catch_up)
        return self

    def session_is(self, what, **want):
        def now():
            return {key: self.stream.session[key] for key in want}
        self.wait(lambda: now() == want, lambda: f'{what}: {want}, not {now()}')

    def refused(self, *command):
        try:
            self.ipc(*command)
        except Failed as error:
            return str(error)
        raise AssertionError(f'{command} is not refused')


def keyboard():
    """The layout, the choice and the locks of the keyboard that the user has."""
    def shown(layout, layouts=(US, DE, FR), capslock=False, numlock=False):
        return {'layout': layout, 'layouts': list(layouts), 'capslock': capslock, 'numlock': numlock}

    with Devices('config("keyboard.layout", "us,de,fr")') as stage:
        def layout(*args):
            return stage.ipc('wm', '--keyboard-layout', *args)

        stage.session_is('only a virtual keyboard', keyboard=None)
        assert 'there is no keyboard' in stage.refused('wm', '--keyboard-layout', 'next')
        stage.fake('keys plug')
        stage.session_is('a keyboard', keyboard=shown(US))
        stage.fake('keys layout 1')
        stage.session_is('a key chooses', keyboard=shown(DE))
        stage.fake(f'keys layout 1 {CAPS}')
        stage.session_is('caps lock', keyboard=shown(DE, capslock=True))
        for name, want in ('next', FR), ('next', US), ('prev', FR), ('prev', DE), ('us', US), (FR, FR), ('de', DE):
            layout(name)
            stage.session_is(name, keyboard=shown(want, capslock=True))
        stage.fake(f'keys layout 1 {NUM}')
        stage.session_is('num lock', keyboard=shown(DE, numlock=True))
        revision = stage.stream.revision
        stage.ipc('config', 'keyboard.repeat_rate', '30')
        layout('de')
        stage.ipc('query', '-T')
        assert stage.stream.revision == revision, 'the stream says what it said before'
        error = stage.refused('wm', '--keyboard-layout', 'es')
        assert "no layout 'es'" in error and all(f"'{name}'" in error for name in (US, DE, FR)), error
        stage.ipc('config', 'keyboard.layout', 'us')
        stage.session_is('one layout', keyboard=shown(US, [US], numlock=True))
        assert 'one layout' in stage.refused('wm', '--keyboard-layout', 'next')
        stage.fake('keys unplug')
        stage.session_is('unplugged', keyboard=None)


def monitor():
    """A touch screen and a pen belong to the monitor that input() names, each device to its own."""
    with Devices() as stage:
        stage.ipc('monitor', 'HEADLESS-2', '-n', 'desk')
        for name, output in ('left', 'HEADLESS-1'), ('right', 'desk'):
            stage.ipc('monitor', output, '-f')
            stage.open(name, 'touch', 'pen')

        def tap(what, **want):
            stage.forget()
            stage.do('fake touch down 7 .5 .5; fake touch up 7')
            stage.expect(f'a tap: {what}', **{'left': '', 'right': ''} | {name: 'down 7 640 360; up 7' for name in want})

        def draw(what, name):
            stage.forget()
            stage.do('fake pen in .5 .5; fake pen out .5 .5')
            stage.expect(f'a pen: {what}', **{'left': '', 'right': ''} | {name: 'pen-in; pen-motion 640 360; pen-out'})

        def set_monitor(device, value):
            stage.ipc('config', '-i', device, 'input.monitor', value)

        for _ in range(2):
            tap('nobody knows the monitor')
        told = [line for line in stage.log.read_text().splitlines() if "'fake panel'" in line and 'several monitors' in line]
        assert len(told) == 1 and 'input.monitor' in told[0], told
        for value in 'HEADLESS-2', 'desk', 'unknown:unknown:HEADLESS-2':
            set_monitor('fake panel', value)
            tap(value, right=1)
        set_monitor('type:touch', 'HEADLESS-1')
        tap('the name wins over the type', right=1)
        stage.do('fake panel HEADLESS-1')
        tap('and over what the device says', right=1)
        set_monitor('fake panel', 'gone')
        tap('a monitor that is not there')
        set_monitor('fake panel', '')
        tap('what the device says', left=1)

        stage.ipc('config', 'input.tablet_monitor', 'HEADLESS-1')
        draw('the setting for all of them', 'left')
        set_monitor('fake tablet', 'desk')
        draw('its own monitor', 'right')
        devices = {d['name']: d for d in json.loads(stage.ipc('query', '--devices'))}
        assert devices['fake tablet']['settings']['monitor'] == 'desk', devices['fake tablet']
        set_monitor('fake touchpad', 'desk')
        devices = {d['name']: d for d in json.loads(stage.ipc('query', '--devices'))}
        assert devices['fake touchpad']['unsupported'] == ['monitor'], devices['fake touchpad']


globals()[sys.argv[1]]()
