#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The input devices as a shell and a user see them: in the event stream, by command and by the settings of input()."""
import json
import signal
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, pixel  # noqa: E402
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

    def load(self, text):
        (self.path/'config/shale/init.lua').write_text(text)
        self.signal(signal.SIGUSR1)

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


TOGGLE = '''
on("device", function(new, old)
    if new and old and new.type == "touchpad" then shale.run("config", "outer_gap", new.active and 1 or 2) end
end)
bind("F5", function()
    local off = shale.run("config", "-i", "type:touchpad", "input.enabled") == "false"
    shale.run("config", "-i", "type:touchpad", "input.enabled", tostring(off))
end)
'''


# What is on the device, the size of the device in mm, a place on it, and where that is on the monitor of 1280x720.
SHAPES = (
    ('taller than the monitor', '160 100', '.5 .5', '640 400'),
    ('its far edge', '160 100', '.5 .9', '640 719.996'),
    ('the strip below', '160 100', '.5 .99', '640 719.996'),
    ('between two pixels', '160 100', '.3333 .4321', '426.625 345.68'),
    ('wider than the monitor', '200 100', '.4 .5', '576 360'),
    ('the strip on the right', '200 100', '.99 .5', '1280 360'),
    ('the same shape', '160 90', '.25 .75', '320 540'),
)


def shape():
    """A circle on a tablet or a touch screen is one on a monitor of another shape, and the whole monitor stays within reach."""
    with Devices() as stage:
        stage.ipc('monitor', 'HEADLESS-1', '-f')
        stage.open('left', 'touch', 'pen')

        def info(name):
            return next(d for d in json.loads(stage.ipc('query', '--devices')) if d['name'] == name)

        def reaches(what, place, want):
            stage.forget()
            stage.do(f'fake pen in {place}; fake pen out {place}; fake touch down 7 {place}; fake touch up 7')
            stage.expect(what, left=f'pen-in; pen-motion {want}; pen-out; down 7 {want}; up 7')

        def turn(value):
            for kind in 'touch', 'tablet':
                stage.ipc('config', '-i', f'type:{kind}', 'input.map_keep_shape', value)

        def complaints():
            return [line for line in stage.log.read_text().splitlines() if 'map_keep_shape' in line and 'size' in line]

        for device in 'fake panel', 'fake tablet':
            stage.ipc('config', '-i', device, 'input.monitor', 'HEADLESS-1')
        stage.fake('size 160 100')
        reaches('off', '.5 .5', '640 360')
        turn('true')
        assert info('fake tablet')['settings']['map_keep_shape'] is True, info('fake tablet')
        for what, size, place, want in SHAPES:
            stage.fake('size', size)
            reaches(what, place, want)

        stage.fake('size 160 100')
        stage.ipc('config', '-m', 'HEADLESS-1', 'underscan.top', '40')
        reaches('with underscan: the shape of the whole monitor', '.5 .5', '640 360')
        stage.ipc('config', '-m', 'HEADLESS-1', 'underscan.top', '0')
        stage.ipc('monitor', 'HEADLESS-1', '--transform', '90')
        reaches('a monitor on its side', '.5 .5', '400 640')
        stage.ipc('monitor', 'HEADLESS-1', '--transform', 'normal')

        stage.ipc('config', '-i', 'fake tablet', 'input.monitor', '')
        stage.fake('pen out .5 .5')
        stage.forget()
        stage.do('fake pen in .25 .225; fake pen out .25 .225')
        stage.expect('a tablet for both monitors: their shape', left='pen-in; pen-motion 640 360; pen-out')
        stage.ipc('config', '-i', 'fake tablet', 'input.monitor', 'HEADLESS-1')

        assert complaints() == [], complaints()
        stage.fake('size 0 0')
        assert "'fake tablet' does not report its size in mm" in stage.refused('config', '-i', 'fake tablet', 'input.map_keep_shape', 'true')
        for _ in range(2):
            stage.ipc('config', 'input.map_keep_shape', 'true')  # each one reads the settings again
        reaches('a device without a size', '.5 .5', '640 360')
        assert info('fake tablet')['unsupported'] == ['map_keep_shape'], info('fake tablet')
        assert [sum(name in line for line in complaints()) for name in ("'fake panel'", "'fake tablet'")] == [1, 1], complaints()


def part():
    """A pen covers a part of its monitor. The part has the real size of the tablet or one that the user gives, a command
    moves it, and it holds over all but the next command. The monitor has 2 px for each mm."""
    config = """config("drop_preview.fill_alpha", 1) config("drop_preview.fade_duration_ms", 0) config("drop_preview.duration_ms", 0)
        input("fake tablet", {monitor = "HEADLESS-1", map_size = "%s"})"""
    with Devices(config % '', FAKE_GLASS='640x360') as stage:
        stage.ipc('monitor', 'HEADLESS-1', '-f')
        stage.open('left', 'touch', 'pen')

        def info(name='fake tablet'):
            return next(d for d in json.loads(stage.ipc('query', '--devices')) if d['name'] == name)

        def configure(option, value, device='fake tablet'):
            stage.ipc('config', '-i', device, f'input.{option}', value)

        def covers(what, x, y, width, height):
            """What the query says, and where the pen is in two corners of the tablet."""
            assert info()['map'] == dict(x=x, y=y, width=width, height=height), f"{what}: {info()['map']}"
            for at, (px, py) in {'0 0': (x, y), '.5 .5': (x + width / 2, y + height / 2)}.items():
                stage.forget()
                stage.do(f'fake pen in {at}; fake pen out {at}')
                stage.expect(what, left=f'pen-in; pen-motion {px:g} {py:g}; pen-out')

        def is_shown(x, y, width, height):
            """The colour of the preview in two corners of the box."""
            frame = stage.capture('HEADLESS-1')
            return [pixel(frame, *at)[:3] == (0x5c, 0xc4, 0xc4) for at in ((x + 20, y + 20), (x + width - 20, y + height - 20))] == [True] * 2

        assert info()['map'] is None and info()['settings']['map_size'] == '', info()
        assert 'covers its whole monitor' in stage.refused('wm', '-i', 'fake tablet', '--map-position', 'pointer')
        assert 'input.map_size' in stage.refused('wm', '--map-position', 'pointer')
        assert 'does not report its size in mm' in stage.refused('config', '-i', 'fake tablet', 'input.map_size', 'actual')
        assert 'actual, or a size' in stage.refused('config', '-i', 'fake tablet', 'input.map_size', 'big')

        stage.fake('size 160 100')
        configure('map_size', 'actual')
        stage.until(lambda: is_shown(480, 260, 320, 200), 'the outline when it is turned on')
        stage.until(lambda: not is_shown(480, 260, 320, 200), 'no outline a moment later')
        covers('the real size, in the middle', 480, 260, 320, 200)
        configure('map_position', '0,-10')
        covers('a place of the config', 0, 510, 320, 200)
        configure('map_size', '50%x400')
        covers('a size of the config', 0, 310, 640, 400)
        configure('map_size', '4000x4000')
        covers('a size that is too large', 0, 0, 1280, 720)
        configure('map_size', 'actual')
        configure('map_position', '50%,50%')

        # The command. The part stays on the monitor, and a new one counts when the pen comes near the next time.
        stage.move(400, 300)
        stage.ipc('wm', '--map-position', 'pointer')
        stage.until(lambda: is_shown(240, 200, 320, 200), 'the outline when it moves')
        covers('around the pointer', 240, 200, 320, 200)
        stage.forget()
        stage.do('fake pen in .5 .5; fake pen down .5 .5')
        stage.move(1270, 5)
        stage.ipc('wm', '-i', 'type:tablet', '--map-position', 'pointer')
        assert info()['map']['x'] == 960 and not is_shown(960, 0, 320, 200), info()  # no outline while somebody draws
        stage.do('fake pen move .25 .25; fake pen up .25 .25; fake pen out .25 .25')
        stage.expect('a stroke stays where it began', left='pen-in; pen-motion 400 300; pen-motion 400 300; '
                     'pen-down; pen-motion 320 250; pen-motion 320 250; pen-up; pen-out')
        covers('in the corner', 960, 0, 320, 200)

        # Beside the shape, and a touch screen that has a part too.
        stage.ipc('wm', '--map-position', 'config')
        configure('map_size', '400x400')
        configure('map_keep_shape', 'true')
        stage.forget()
        stage.do('fake pen in .25 .5; fake pen out .25 .5')
        stage.expect('the shape of the part', left='pen-in; pen-motion 600 360; pen-out')
        for option, value in ('monitor', 'HEADLESS-1'), ('map_size', '50%x50%'), ('map_position', '0,0'):
            configure(option, value, 'fake panel')
        stage.forget()
        stage.do('fake touch down 7 .5 .5')
        configure('map_position', '100%,100%', 'fake panel')
        stage.do('fake touch motion 7 .25 .5; fake touch up 7; fake touch down 7 .5 .5; fake touch up 7')
        stage.expect('a finger, and its next stroke', left='down 7 320 180; slide 7 160 180; up 7; down 7 960 540; up 7')
        configure('map_size', '', 'fake panel')
        configure('map_keep_shape', 'false')
        configure('map_size', 'actual')

        # It holds: another scale, a reload, the tablet and the monitor away and back.
        stage.move(640, 360)
        stage.ipc('wm', '--map-position', 'pointer')
        stage.ipc('monitor', 'HEADLESS-1', '--scale', '2')
        covers('another scale', 240, 130, 160, 100)
        stage.ipc('monitor', 'HEADLESS-1', '--scale', '1')
        stage.move(400, 300)
        stage.ipc('wm', '--map-position', 'pointer')
        stage.load(config % 'actual' + ' config{border_width = 0, outer_gap = 0}')
        stage.wait(lambda: stage.stream.session['config']['loads'] == 2, 'the reload')
        covers('a reload', 240, 200, 320, 200)
        stage.fake('pen unplug')
        stage.fake('pen plug')
        covers('the tablet again', 240, 200, 320, 200)
        stage.ipc('monitor', 'HEADLESS-1', '--enabled', 'false')
        assert info()['map'] is None, info()
        stage.ipc('monitor', 'HEADLESS-1', '--enabled', 'true')
        stage.measure()
        stage.wait(lambda: info()['map'] is not None, 'the monitor')
        left = next(m['box']['x'] for m in stage.state().monitors.values() if m['connector'] == 'HEADLESS-1')
        assert info()['map'] == dict(x=left + 240, y=200, width=320, height=200), info()

        stage.move(1280 - left + 200, 300)
        assert "not on 'HEADLESS-1'" in stage.refused('wm', '--map-position', 'pointer')
        stage.ipc('monitor', 'HEADLESS-1', '-f')
        stage.open('beside')
        stage.ipc('wm', '--map-position', 'window')
        box = stage.windows()['beside']['box']
        assert box['width'] == 640 and info()['map'] == dict(x=box['x'] + 160, y=260, width=320, height=200), (box, info())
        stage.ipc('wm', '--map-position', 'config')
        assert info()['map']['x'] == left + 480, info()
        assert "no touch screen or tablet 'fake mouse'" in stage.refused('wm', '-i', 'fake mouse', '--map-position', 'pointer')
        assert 'pointer|window|config' in stage.refused('wm', '--map-position', 'here')


def use():
    """A touchpad goes off by a setting, which a key can turn, or while a mouse is there. The stream and a hook say so."""
    with Devices(TOGGLE) as stage:
        def active(name):
            return next((d['active'] for d in stage.stream.devices.values() if d['name'] == name), None)

        def is_active(what, want, name='fake touchpad', scrolls=None):
            stage.wait(lambda: active(name) is want, lambda: f'{what}: {name} is {active(name)}, not {want}')
            stage.forget()
            stage.do('fake touchpad scroll 10')
            stage.expect(what, a='scroll 10' if (want if scrolls is None else scrolls) else '')

        def configure(option, value, device='type:touchpad'):
            stage.ipc('config', '-i', device, f'input.{option}', value)

        def info(name):
            return next(d for d in json.loads(stage.ipc('query', '--devices')) if d['name'] == name)

        stage.open('a', 'pointer')
        stage.do('to a 30 30')
        assert {(d['name'], d['type'], d['active']) for d in stage.stream.devices.values()} == {
            ('fake panel', 'touch', True), ('fake tablet', 'tablet', True), ('fake pad', 'tablet_pad', True),
            ('fake touchpad', 'touchpad', True), ('fake lid', 'switch', True)}, stage.stream.devices
        is_active('as before', True)
        configure('enabled', 'false')
        is_active('off', False)
        assert stage.ipc('config', 'outer_gap').strip() == '2', 'the hook'
        assert info('fake touchpad')['settings']['enabled'] is False, info('fake touchpad')
        for want in True, False, True:
            stage.key(63)
            is_active('a key turns it', want)
        assert stage.ipc('config', 'outer_gap').strip() == '1', 'the hook'

        configure('disable_with_mouse', 'true')
        is_active('no mouse is there', True)
        stage.fake('wheel plug')
        is_active('the media keys of a keyboard are no mouse', True)
        stage.fake('mouse plug')
        is_active('a mouse is there', False)
        is_active('the mouse itself', True, 'fake mouse', scrolls=False)
        configure('enabled', 'false', 'fake mouse')
        is_active('a mouse that is off does not count', True)
        configure('enabled', 'true', 'fake mouse')
        configure('disable_with_mouse', 'true', 'fake mouse')
        is_active('a mouse does not wait for itself', False)
        assert info('fake mouse')['unsupported'] == ['disable_with_mouse'], info('fake mouse')
        stage.fake('mouse unplug')
        is_active('the mouse is gone', True)
        stage.wait(lambda: active('fake mouse') is None, 'the mouse to leave the stream')

        # A keyboard stays: it is the way back, and the one into a locked session.
        stage.fake('keys plug')
        stage.ipc('config', 'input.enabled', 'false')
        configure('enabled', 'false')
        stage.wait(lambda: active('fake touchpad') is False and active('fake keys') is True, 'all but the keyboard to be off')
        configure('enabled', 'false', 'fake keys')
        stage.ipc('query', '-T')
        assert active('fake keys') and info('fake keys')['unsupported'] == ['enabled'], info('fake keys')


STAGES = '''idle({{{{timeout_ms = 1, action = "echo lock >> {file}"}},
      {{timeout_ms = 2, action = "true", power = "plugged_in"}}, {{timeout_ms = 3, action = "true or false", power = "battery"}}}})
'''


def laptop():
    """The session says how the laptop stands, at the moment of a change, and the idle time can go by the battery."""
    with tempfile.TemporaryDirectory() as folder:
        power, ran = Path(folder)/'power', Path(folder)/'ran'

        def supply(name, **files):
            (power/name).mkdir(parents=True, exist_ok=True)
            for file, text in files.items():
                (power/name/file).write_text(text + '\n')

        supply('hidpp_battery_0', type='Battery', scope='Device', status='Discharging')  # a mouse
        with Devices(SHALE_POWER_SUPPLY_DIR=str(power)) as stage:
            def change(name, **files):
                supply(name, **files)
                stage.fake('power changed')

            def is_now(what, **want):
                stage.session_is(what, **{'lid_closed': False, 'tablet_mode': False, 'on_battery': False} | want)

            is_now('a desktop')
            stage.fake('lid on')
            is_now('the lid closes', lid_closed=True)
            stage.fake('tablet_mode on')
            is_now('and the tablet mode', lid_closed=True, tablet_mode=True)
            stage.fake('lid off')
            is_now('the lid opens', tablet_mode=True)
            stage.fake('lid on')
            stage.fake('unplug')
            is_now('the device of the lid is gone')

            change('BAT0', type='Battery', status='Discharging')
            is_now('a battery alone', on_battery=True)
            change('AC', type='Mains', online='1')
            is_now('plugged in before the battery says so')
            change('BAT0', status='Not charging')
            is_now('a battery that waits')
            change('AC', online='0')
            is_now('unplugged before the battery says so', on_battery=True)

            stage.load(STAGES.format(file=ran))
            stage.session_is('the stage for the battery', idle='true or false')
            change('AC', online='1')
            stage.session_is('the stage for the plug', idle='true')
            change('AC', online='0')
            stage.ipc('query', '-T')
            time.sleep(.1)
            stage.session_is('a stage runs once in an idle time', idle='true')
            assert ran.read_text().splitlines() == ['lock'], ran.read_text()
            stage.hand('key', '30', '1')  # without the release: each input starts an idle time, and a stage can run between the two
            stage.session_is('the next idle time', idle='true or false')
            stage.until(lambda: ran.read_text().splitlines() == ['lock'] * 2, lambda: f'the first stage again: {ran.read_text().split()}')


Q1, CORNE, CORNE_BLUETOOTH = '3434:0100:Keychron Keychron Q1', '1d50:615e:ZMK Project Corne:0A1B2C3D', '1d50:615e:Corne:c1:23:45:67:89:ab'
BOARDS = [Q1, Q1, Q1, CORNE, CORNE_BLUETOOTH, '1d50:615e:ZMK Project Corne:FFFFFFFF', '1d50:615e:ZMK Project Sofle:11223344']
PL, ES = 'Polish', 'Spanish'
# After the lines of init.lua: the layout of each keyboard of fake_libinput.c. A step can be a command, and then its error.
LAYOUTS = [
    ('all are alike', '', [US] * 7),
    ('a line for the board reaches all of its keyboards', f'input("{Q1}", {{layout = "fr"}})', [FR] * 3 + [US] * 4),
    ('so does its name without the word of the kernel', 'input("Keychron Keychron Q1", {layout = "fr"})', [FR] * 3 + [US] * 4),
    ('two of one model have a serial number', f'input("{CORNE}", {{layout = "de"}})', [US] * 3 + [DE] + [US] * 3),
    ('the name is for both, and the identity wins', f'input("ZMK Project Corne", {{layout = "fr"}}) input("{CORNE}", {{layout = "de"}})',
     [US] * 3 + [DE, US, FR, US]),
    ('over Bluetooth it is another one, with a line of its own', f'input("{CORNE}", {{layout = "de"}}) input("Corne", {{layout = "de"}})',
     [US] * 3 + [DE, DE, US, US]),
    ('the full name wins over the short one', 'input("Keychron Keychron Q1", {layout = "fr"}) input("Keychron Keychron Q1 Keyboard", {layout = "de"})',
     [FR, DE, FR] + [US] * 4),
    ('a type', f'input("type:keyboard", {{layout = "pl"}}) input("{CORNE}", {{layout = "de"}})', [PL] * 3 + [DE] + [PL] * 3),
    ('only the variant', f'config("keyboard.layout", "de") input("{CORNE}", {{variant = "nodeadkeys"}})',
     [DE] * 3 + ['German (no dead keys)'] + [DE] * 3),
    ('a command', ['config', '-i', CORNE, 'keyboard.layout', 'es'], None),
    ('a command that takes it back', ['config', '-i', CORNE, 'keyboard.variant', ''], [DE] * 3 + [ES] + [DE] * 3),
    ('a layout that does not exist', ['config', '-i', CORNE, 'keyboard.layout', 'nowhere'],
     f"the keyboard settings of '{CORNE}' do not produce a valid keymap (layout 'nowhere')"),
    ('the last one stays', '', None),
    ('nor in the file', f'input("{CORNE}", {{layout = "de"}})', [US] * 3 + [DE] + [US] * 3),
    ('which keeps the last one too', f'input("{CORNE}", {{layout = "nowhere"}}) input("{Q1}", {{layout = "fr"}})', [FR] * 3 + [DE] + [US] * 3),
]


def boards():
    """Keyboards of QMK and ZMK, each with its layout. One board is several devices, and one line is for all of them."""
    with Devices() as stage:
        def layouts():
            got = []
            for number in range(len(BOARDS)):
                stage.fake('board', 'type', number)
                stage.ipc('query', '-T')
                stage.stream.catch_up()
                got.append(stage.stream.session['keyboard']['layout'])
            return got

        for number in range(len(BOARDS)):
            stage.fake('board', 'plug', number)
        stage.wait(lambda: [d['identity'] for d in stage.stream.devices.values() if d['type'] == 'keyboard'] == BOARDS,
                   lambda: f'the identities: {stage.stream.devices}')
        info = [d for d in json.loads(stage.ipc('query', '--devices')) if d['identity'] in BOARDS]
        assert [d['identity'] for d in info] == BOARDS and info[3]['name'] == 'ZMK Project Corne Keyboard', info
        wrong = []
        for what, step, want in LAYOUTS:
            if isinstance(step, list):
                error = None
                try:
                    stage.ipc(*step)
                except Failed as failed:
                    error = str(failed)
                if isinstance(want, str) and want not in str(error) or not isinstance(want, str) and error:
                    wrong.append(f'{what}: {error}')
            else:
                stage.load(step)
                stage.ipc('query', '-T')
            if isinstance(want, list) and (got := layouts()) != want:
                wrong.append(f'{what}: {got}, not {want}')
        errors = stage.stream.session['config']['errors']
        assert len(errors) == 1 and f"the keyboard settings of '{CORNE}' do not produce a valid keymap (layout 'nowhere')" in errors[0], errors
        assert not wrong, '\n' + '\n'.join(wrong)

        # Each has the choice of its own layouts, and keeps it over a change for another one.
        stage.load(f'input("{CORNE}", {{layout = "us,de"}})')
        stage.fake('board type 3')
        stage.ipc('wm', '--keyboard-layout', 'de')
        assert layouts() == [US] * 3 + [DE] + [US] * 3, layouts()
        stage.ipc('config', '-i', Q1, 'keyboard.layout', 'fr')
        assert layouts() == [FR] * 3 + [DE] + [US] * 3, layouts()
        assert stage.ipc('config', '-i', CORNE, 'keyboard.layout').strip() == 'us,de'
        info = [d for d in json.loads(stage.ipc('query', '--devices')) if d['identity'] == Q1]
        assert [d['settings']['layout'] for d in info] == ['fr'] * 3, info
        stage.fake('mouse plug')
        stage.ipc('config', '-i', 'fake mouse', 'keyboard.layout', 'fr')
        mouse = next(d for d in json.loads(stage.ipc('query', '--devices')) if d['name'] == 'fake mouse')
        assert mouse['unsupported'] == ['layout'] and mouse['identity'] == 'unknown:unknown:fake mouse', mouse


def nowhere():
    """A layout that does not exist leaves a keyboard without a keymap. shale goes on, and one with a layout of its own works."""
    with Devices(f'input("fake keys", {{options = "ctrl:nocaps"}})\ninput("{Q1}", {{layout = "de"}})', XKB_DEFAULT_LAYOUT='nowhere') as stage:
        for device, text in ('keys plug', 'keys layout 1 2'), ('board plug 3', 'board type 3'):  # with a line of its own, and without
            stage.fake(device)
            stage.fake(text)
        assert stage.stream.session['keyboard'] is None, stage.stream.session
        assert 'no keyboard with a layout' in stage.refused('wm', '--keyboard-layout', 'next')
        stage.fake('board plug 0')
        stage.fake('board type 0')
        stage.session_is('a layout of its own', keyboard={'layout': DE, 'layouts': [DE], 'capslock': False, 'numlock': False})
        stage.ipc('config', 'keyboard.layout', 'fr')
        stage.fake('board type 3')
        stage.session_is('a layout that exists', keyboard={'layout': FR, 'layouts': [FR], 'capslock': False, 'numlock': False})


globals()[sys.argv[1]]()
