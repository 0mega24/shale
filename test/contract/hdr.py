#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A monitor in HDR: the memory of the monitor has PQ and BT.2020 in 10 bit, and a mirror and all programs that take a picture see the
desktop as before."""
import os
import subprocess
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG  # noqa: E402
from stage import Stage  # noqa: E402
from wire import Wire  # noqa: E402

GREY, BLACK = '808080', '000000'
MONITOR, OTHER = 'HEADLESS-1', 'HEADLESS-2'
CONFIG = '''config{["animation.profile"] = "none", ["zoom.max"] = 8, ["idle.power_fade_ms"] = 0}
rule("a", {state = "floating", size = "160x96", position = "640,300"}) rule("red", {state = "floating", size = "160x96", position = "0,0"})
rule("leaf", {state = "floating", size = "160x96", position = "160,0"}) rule("white", {state = "floating", size = "160x96", position = "320,0"})
rule("film", {state = "fullscreen"}) rule("bright", {state = "floating", size = "400x200", position = "100,300"})
'''
CORNERS = 'config{["animation.profile"] = "none", ["corner.radius"] = 12, ["zoom.max"] = 8}'
SDR, PQ, SRGB, BT2020, MASTERING = '2', '11', '1', '6', '5'  # in color-management-v1
SHIMS = ('FAKE_INPUT_SO', 'FAKE_EDID_SO', 'FAIL_COMMIT_SO', 'MONITOR_MEMORY_SO', 'FAKE_HDR_SO', 'GPU_RESET_SO')


class Lit(Stage):
    def __init__(self, config=CONFIG):
        super().__init__(config, LD_PRELOAD=':'.join(os.environ[name] for name in SHIMS), HDR_MONITORS=MONITOR)
        self.env |= {'MONITOR_MEMORY': str(self.path), 'HDR_LOG': str(self.path/'frames'), 'HDR_REFUSE': str(self.path/'no-hdr'),
                     'GPU_RESET': str(self.path/'reset')}
        self.frames = self.path/'frames'
        self.frames.write_text('')

    def hdr(self, on):
        self.ipc('config', '-m', MONITOR, 'hdr', 'true' if on else 'false')

    def last(self):
        """The signal, format and width of the last frame, whether it brought a change, the bits of the cable, how often it
        was drawn, whether the kernel has a gamma table and the nits that the monitor is told."""
        lines = self.frames.read_text().splitlines()
        return lines[-1].split()[1:] if lines else []

    def ten(self, x, y):
        """Red, green and blue in the memory of the monitor, 0 to 1023, at a pixel of it."""
        path, *numbers = (self.path/MONITOR).read_text().split()
        offset, stride, _, _ = map(int, numbers)
        try:
            with open(path, 'rb') as memory:
                word = int.from_bytes(os.pread(memory.fileno(), 4, offset + y * stride + x * 4), 'little')
        except OSError:  # the next frame has other memory
            return -9, -9, -9
        return tuple(word >> shift & 1023 for shift in (0, 10, 20))

    def pictures(self, x, y):
        """The color of a place in a picture of each protocol."""
        done = subprocess.run([os.environ['SCREENCOPY_CLIENT_BIN'], MONITOR, '--area', str(x), str(y), '20', '20'], env=self.env,
                              capture_output=True, text=True, timeout=HANG)
        return self.look(MONITOR, x, y, 20, 20), done.stdout.split()[-1] if done.returncode == 0 else done.stderr

    def buffers(self):
        """How many pictures of the size of a monitor shale holds."""
        found = 0
        for fd in Path(f'/proc/{self.server.pid}/fd').iterdir():
            try:
                found += 'dmabuf' in os.readlink(fd)
            except OSError:  # closed now
                pass
        return found

    def lit(self, x, y, color, night=None):
        want = signal_of(color, night=night)
        self.until(lambda: self.last()[:2] == ['hdr', 'XB30'] and self.last()[4] == '10' and all(abs(g - w) <= 1 for g, w in zip(self.ten(x, y), want)),
                   lambda: f'{color} at {x}, {y}: {self.last()} {self.ten(x, y)}, not {want}')


def signal_of(color, white=203, night=None):
    """What SMPTE ST 2084 and BT.2087 give for a color of the desktop, whose white has 203 nits. night: the end of the gamma table
    for each color."""
    light = [(int(color[i:i + 2], 16) / 255) ** (BEND if night else 1) * end for i, end in zip((0, 2, 4), night or (1, 1, 1))]
    light = [value ** 2.2 * white / 10000 for value in light]
    wide = [sum(part * value for part, value in zip(row, light)) for row in
            ((.6274, .3293, .0433), (.0691, .9195, .0114), (.0164, .0880, .8956))]
    return tuple(round(1023 * ((.8359375 + 18.8515625 * y ** .1593017578125) / (1 + 18.6875 * y ** .1593017578125)) ** 78.84375) for y in wide)


def nits_of(code):
    """The nits of a value in PQ, 0 to 1023."""
    part = (code / 1023) ** (1 / 78.84375)
    return (max(part - .8359375, 0) / (18.8515625 - 18.6875 * part)) ** (1 / .1593017578125) * 10000


def seen_of(color):
    """What a monitor without HDR shows of a color in PQ and BT.2020: light above white and other colors are cut."""
    light = [nits_of(int(color[i:i + 2], 16) * 1023 / 255) / 203 for i in (0, 2, 4)]
    return tuple(min(max(sum(part * value for part, value in zip(row, light)), 0), 1) ** (1 / 2.2) * 255 for row in
                 ((1.6605, -.5876, -.0728), (-.1246, 1.1329, -.0083), (-.0182, -.1006, 1.1187)))


BEND = 1.3  # the gamma tables here are no straight lines
PLACES = ((80, 40, 'ff0000'), (240, 40, '20c040'), (400, 40, 'ffffff'), (700, 340, GREY), (900, 600, BLACK))


def fill(stage):
    """Three windows with a color of their own, and a grey one."""
    wire = Wire(stage)
    for name, color in ('red', 'ffff0000'), ('leaf', 'ff20c040'), ('white', 'ffffffff'):
        wire.window(name, '160', '96')
        wire.buffer(f'{name}.now', '160', '96', color)
        wire(f'{name}.attach', f'{name}.now', '0', '0')
        wire(f'{name}.damage', '0', '0', '160', '96')
        wire(f'{name}.commit')
    stage.open('a')
    stage.move(1000, 700)
    stage.still()


def plain(stage):
    stage.until(lambda: stage.last()[:2] == ['sdr', 'XR24'] and stage.last()[4] == '8', lambda: f'no HDR, {stage.last()}')
    for x, y, color in PLACES:
        stage.until(lambda: stage.shown(MONITOR, x, y, 2, 2) == color, lambda: f'{color} at {x}, {y}: {stage.shown(MONITOR, x, y, 2, 2)}')


def lit(stage):
    for x, y, color in PLACES:
        stage.lit(x, y, color)


def colors(stage):
    """What the monitor gets, and that a mirror and the monitor after it are as if there were no HDR."""
    fill(stage)
    stage.ipc('monitor', OTHER, '--mirror', MONITOR)
    stage.measure()
    stage.move(1000, 700)
    plain(stage)
    before = stage.capture(MONITOR)
    for turn in 1, 2:
        stage.hdr(True)
        lit(stage)
        for x, y, color in PLACES:
            stage.until(lambda: stage.shown(OTHER, x, y, 2, 2) == color, lambda: f'the mirror, {color}: {stage.shown(OTHER, x, y, 2, 2)}')
        news = [line for line in stage.frames.read_text().splitlines() if 'hdr XB30 1280 new 10' in line]
        assert len(news) == turn, f'{len(news)} changes to HDR'

        stage.do('to a 5 5')  # a small change after the first frames
        stage.do('move 1000 700')
        lit(stage)
        stage.ipc('config', '-m', MONITOR, 'tilt', '5')
        stage.lit(700, 360, GREY)
        stage.lit(2, 2, BLACK)  # the red window is not at the corner of the glass any more
        stage.ipc('config', '-m', MONITOR, 'tilt', '0')
        lit(stage)
        stage.ipc('monitor', MONITOR, '--zoom', '2')
        stage.until(lambda: stage.last()[0] == 'hdr', stage.last)
        stage.ipc('monitor', MONITOR, '--zoom', '1')
        lit(stage)
        stage.hdr(False)
        plain(stage)
        assert stage.capture(MONITOR) == before, 'another picture after HDR'


def picture(stage):
    """Programs that take pictures get the desktop as without HDR, also while it changes, and no private window. The copy for
    them is made only in HDR, and only for them."""
    fill(stage)
    stage.start('back')('layer', 'back', 'background', '0')
    places = [(x, y, color if color != BLACK else GREY) for x, y, color in PLACES]

    def shows(on):
        for x, y, color in places:
            if on:
                stage.lit(x, y, color)
            else:
                stage.until(lambda: stage.last()[0] == 'sdr' and stage.shown(MONITOR, x, y, 2, 2) == color,
                            lambda: f'{color} at {x}, {y}: {stage.shown(MONITOR, x, y, 2, 2)}')
    shows(False)
    few = stage.buffers()
    stage.hdr(True)
    shows(True)
    assert stage.buffers() > few, 'no buffers of HDR to see'
    stage.hdr(False)
    shows(False)
    assert stage.buffers() == few, 'a buffer of HDR is left'
    before = stage.capture(MONITOR)

    def passes():
        """Of two frames in which a window draws, and draws back."""
        stage.still()
        lines = len(stage.frames.read_text().splitlines())
        for _ in range(2):
            stage.named['a']('blink', 'a')
            stage.still()
        return [line.split()[6] for line in stage.frames.read_text().splitlines()[lines:]]

    recorder = stage.client()
    without = passes()
    recorder('watch', MONITOR, '0', '0', '20', '20')
    assert passes() == without, 'a copy without HDR'
    recorder.kill()
    stage.hdr(True)
    shows(True)
    alone = passes()
    assert alone != without, 'no pass of HDR to see'
    recorder = stage.client()
    recorder('watch', MONITOR, '0', '0', '20', '20')
    assert passes() != alone, 'no copy to see'
    recorder.kill()
    assert passes() == alone, 'a copy without a program that wants it'
    assert stage.capture(MONITOR) == before, 'another picture in HDR'
    for x, y, color in places:
        assert stage.pictures(x, y) == (color, color), (color, stage.pictures(x, y))
    stage.ipc('config', '-m', MONITOR, 'tilt', '5')
    stage.until(lambda: stage.capture(MONITOR) == before, 'the straight picture')
    stage.ipc('config', '-m', MONITOR, 'tilt', '0')
    stage.hdr(False)
    shows(False)

    wire = Wire(stage)  # a recorder that only asks what it gets
    for step in ('bind o wl_output', 'bind sources ext_output_image_capture_source_manager_v1', 'sources.create_source source o',
                 'bind copies ext_image_copy_capture_manager_v1', 'copies.create_session session source 0', 'expect session.shm_format $format',
                 'expect session.done', 'bind shots zwlr_screencopy_manager_v1', 'shots.capture_output shot 0 o', 'expect shot.buffer $shot * * *'):
        wire(*step.split())
    recorder = stage.client()
    recorder('watch', MONITOR, '80', '40', '20', '20')

    def recorded(color):
        stage.wait(lambda: recorder.take(f'watch {MONITOR} {color}'), lambda: f'{color} in the recording: {recorder.events}')
    recorded('ff0000')
    for on in True, False:
        for rule, hidden in ('private=hide', GREY), ('private=black', BLACK):
            stage.hdr(not on)
            shows(not on)
            stage.ipc('rule', '-a', 'red', rule)
            recorded(hidden)
            stage.hdr(on)
            shows(on)  # the window is on the monitor
            assert stage.pictures(80, 40) == (hidden, hidden), (rule, on, stage.pictures(80, 40))
            assert stage.pictures(240, 40) == ('20c040', '20c040'), (rule, on, stage.pictures(240, 40))
            assert not recorder.events, f'{rule}, HDR {on}: {recorder.events}'
            stage.ipc('rule', '-r', 'all')
            recorded('ff0000')
            wire('none', 'session.shm_format', '*')  # it is told nothing new
            wire('shots.capture_output', f'shot.{rule[8:]}.{on}', '0', 'o')
            wire('expect', f'shot.{rule[8:]}.{on}.buffer', '$shot', '*', '*', '*')


def changes(stage):
    """HDR over a dark monitor, another mode, a mirror and a reload; a monitor that refuses it, and one that has none."""
    fill(stage)
    wire = Wire(stage)
    for step in 'bind o wl_output', 'bind m zwlr_output_power_manager_v1', 'm.get_output_power p o':
        wire(*step.split())

    def power(on):
        wire('p.set_mode', on), wire('expect', 'p.mode', on)

    stage.hdr(True)
    lit(stage)
    power('0'), power('1')
    lit(stage)
    power('0'), stage.hdr(False), power('1')
    plain(stage)
    power('0'), stage.hdr(True), power('1')
    lit(stage)
    stage.ipc('monitor', MONITOR, '--mode', '1920x1080')
    stage.until(lambda: stage.last()[:3] == ['hdr', 'XB30', '1920'] and stage.last()[4] == '10', stage.last)
    stage.ipc('monitor', MONITOR, '--mode', '1280x720')
    stage.until(lambda: stage.last()[:3] == ['hdr', 'XB30', '1280'], stage.last)
    stage.ipc('monitor', MONITOR, '--mirror', OTHER)
    stage.until(lambda: stage.last()[:2] == ['sdr', 'XR24'], stage.last)
    stage.ipc('monitor', MONITOR, '--mirror', 'off')
    stage.until(lambda: stage.last()[:2] == ['hdr', 'XB30'], stage.last)
    stage.hdr(False)
    stage.until(lambda: stage.last()[:2] == ['sdr', 'XR24'], stage.last)

    Path(stage.env['HDR_REFUSE']).touch()
    stage.hdr(True)
    stage.until(lambda: 'HEADLESS-1 rejected HDR' in stage.log.read_text(), 'the refusal in the log')
    stage.still()
    assert stage.last()[:2] == ['sdr', 'XR24'], stage.last()
    Path(stage.env['HDR_REFUSE']).unlink()
    stage.hdr(False), stage.hdr(True)
    stage.until(lambda: stage.last()[:2] == ['hdr', 'XB30'], stage.last)
    stage.ipc('config', '-m', OTHER, 'hdr', 'true')
    assert 'HEADLESS-2 has no HDR' in stage.log.read_text()


def film(stage, wire):
    """A fullscreen window with the signal of the monitor, which is the frame as it is. Returns what draws it again."""
    wire.window('film', '1280', '720')
    wire('compositor.create_region', 'all'), wire('all.add', '0', '0', '1280', '720'), wire('film.set_opaque_region', 'all')
    wire('c.get_surface', 'colors', 'film')
    wire('c.create_parametric_creator', 'making')
    wire('making.set_tf_named', PQ), wire('making.set_primaries_named', BT2020)
    wire('making.create', 'signal')
    wire('expect', 'signal.ready', '*')
    wire('colors.set_image_description', 'signal', '0')

    def draw():
        wire('film.attach', 'film.buffer', '0', '0')
        wire('film.damage', '0', '0', '1280', '720')
        wire('film.commit')
    draw()
    stage.move(1500, 700)  # the pointer is a part of the frame
    draw()
    stage.until(lambda: stage.last()[:2] == ['hdr', 'AR24'], stage.last)
    return draw


def window(stage):
    """A session with HDR offers it to windows. A fullscreen one with the signal of the monitor is the frame as it is, until
    something lies over it."""
    wire = Wire(stage)
    wire('bind', 'c', 'wp_color_manager_v1')
    wire('expect', 'c.supported_feature', MASTERING)
    for function in SDR, PQ:
        wire('expect', 'c.supported_tf_named', function)
    for primaries in SRGB, BT2020:
        wire('expect', 'c.supported_primaries_named', primaries)
    draw = film(stage, wire)
    stage.ipc('monitor', MONITOR, '--mode', '1280x720@75')  # a frame of shale brings the bits of the cable back
    draw()
    stage.until(lambda: stage.last()[1] == 'AR24' and stage.last()[4] == '10', stage.last)
    recorder = stage.client()  # it reads what is drawn
    recorder('watch', MONITOR, '80', '40', '20', '20')
    stage.until(lambda: stage.last()[:2] == ['hdr', 'XB30'], stage.last)
    recorder.kill()
    draw()
    stage.until(lambda: stage.last()[:2] == ['hdr', 'AR24'], stage.last)
    stage.hand('layer', 'bar', 'overlay', '40')
    draw()
    stage.until(lambda: stage.last()[:2] == ['hdr', 'XB30'], stage.last)
    stage.hand('close', 'bar')
    draw()
    stage.until(lambda: stage.last()[:2] == ['hdr', 'AR24'], stage.last)

    # How bright the film is, for the tone curve of the monitor, as long as it is there. One that refuses that still shows it
    def says(most, light, frame):
        wire('c.create_parametric_creator', 'making')
        for step in (f'set_tf_named {PQ}', f'set_primaries_named {BT2020}', 'set_mastering_display_primaries 680000 320000 265000 690000 150000 60000 312700 329000',
                     f'set_mastering_luminance 50 {most}', f'set_max_cll {light}', f'set_max_fall {frame}', f'create nits.{most}'):
            wire(*f'making.{step}'.split())
        wire('expect', f'nits.{most}.ready', '*')
        wire('colors.set_image_description', f'nits.{most}', '0')
        draw()
        stage.still()
        draw()
    Path(stage.env['HDR_REFUSE']).touch()
    says(4000, 2000, 400)
    stage.until(lambda: stage.last()[:2] == ['hdr', 'AR24'] and stage.last()[7] == '0/0/0', stage.last)
    Path(stage.env['HDR_REFUSE']).unlink()
    assert 'rejected HDR' not in stage.log.read_text()
    says(1000, 800, 300)
    stage.until(lambda: stage.last()[:2] == ['hdr', 'AR24'] and stage.last()[4] == '10' and stage.last()[7] == '1000/800/300', stage.last)
    stage.move(600, 300)
    stage.until(lambda: stage.last()[:2] == ['hdr', 'XB30'] and stage.last()[7] == '1000/800/300', stage.last)
    wire.close()
    stage.until(lambda: stage.last()[:2] == ['hdr', 'XB30'] and stage.last()[7] == '0/0/0', stage.last)


def inside(stage):
    """A window with HDR that is not alone on its monitor. The monitor gets the light that the window has, a picture and a monitor
    without HDR what fits, also through round corners, half-transparent, and under a blur."""
    fill(stage)
    wire = Wire(stage)
    for step in ('bind c wp_color_manager_v1', 'c.create_parametric_creator making', f'making.set_tf_named {PQ}', f'making.set_primaries_named {BT2020}',
                 'making.create signal', 'expect signal.ready *', 'window bright 400 200', 'c.get_surface colors bright', 'colors.set_image_description signal 0'):
        wire(*step.split())

    def close(what, got, want, off):
        assert all(abs(g - w) <= off for g, w in zip(got, want)), f'{what}: {got}, not {want}'

    def shows(color):
        """In the middle of the window, on both monitors and in a picture."""
        wire.buffer(color, '400', '200', f'ff{color}')
        for word in f'attach {color} 0 0', 'damage 0 0 400 200', 'commit':
            wire(*f'bright.{word}'.split())
        stage.still()
        x, y = stage.at('bright', 200, 100)
        signal = tuple(int(color[i:i + 2], 16) * 1023 / 255 for i in (0, 2, 4))
        dark = 45  # 0.05 nits: a color that sRGB does not have comes back with this much of the others
        close(f'{color} on the monitor', [max(value, dark) for value in stage.ten(x, y)], [max(value, dark) for value in signal], 3)
        width, _, pixels = stage.capture(MONITOR)
        close(f'{color} in a picture', pixels[(y * width + x) * 3:][:3], seen_of(color), 2)
        stage.node('bright', '-m', OTHER)
        stage.still()
        x, y = stage.at('bright', 200, 100)
        box = next(m['box'] for m in stage.state().monitors.values() if m['connector'] == OTHER)
        close(f'{color} without HDR', bytes.fromhex(stage.shown(OTHER, x - box['x'], y - box['y'], 2, 2)), seen_of(color), 2)
        stage.node('bright', '-m', MONITOR)
    for color in '808080', 'c0c0c0', 'ffffff', 'a00000', '00a000', '4060a0', '000000':
        shows(color)
    stage.ipc('config', 'corner.radius', '12')  # a round window takes another way through the renderer
    for color in 'ffffff', 'a00000', '4060a0':
        shows(color)

    # Brighter than white: half of it over black, in a capture of the window alone, and behind glass
    x, y = stage.at('bright', 200, 100)
    shows('c0c0c0')
    stage.ipc('rule', '-a', 'bright', 'opacity=0.5')
    stage.still()
    bright = (nits_of(770) / 203) ** (1 / 2.2)  # as the desktop is drawn, where white is 1

    def drawn(value):
        return signal_of('ffffff', 203 * value ** 2.2)
    close('half-transparent', stage.ten(x, y), drawn(bright / 2), 3)
    stage.ipc('rule', '-r', 'all')
    stage.still()
    close('the window alone', bytes.fromhex(stage.look('bright', 200, 100, 4, 4)), seen_of('c0c0c0'), 2)
    stage.ipc('config', 'blur.enabled', 'true')
    stage.ipc('config', 'blur.noise', '0')
    stage.ipc('rule', '-a', 'a', 'opacity=0.5', 'blur=on', 'blur_xray=off')
    left, top = stage.at('a', 80, 48)
    stage.do(f'node a -v {x - left} {y - top}; node a -f')
    stage.still()
    glass = (1 - .5) * .9 + .5 + .9 - 1  # white, which is all that a blur can have, with blur.contrast and blur.brightness
    close('glass over it', stage.ten(x, y), drawn((128 / 255 + (glass + bright) / 2) / 2), 3)
    stage.do(f'node a -v {left - x} {top - y}')
    stage.ipc('rule', '-r', 'all')

    # White has another light, and the light of the window stays
    stage.ipc('config', '-m', MONITOR, 'sdr_brightness', '400')
    stage.still()
    close('white with 400 nits', stage.ten(400, 40), signal_of('ffffff', 400), 1)
    close('the window beside it', stage.ten(x, y), (770, 770, 770), 3)
    for wrong in '79', '1001', 'bright':
        assert not stage.command('config', '-m', MONITOR, 'sdr_brightness', wrong)['ok'], wrong


def night(stage):
    """A night light. Its gamma table is for the colors of the desktop, so in HDR shale applies it and the kernel, which would do so to the
    signal, has none. A picture is without it, as on any monitor."""
    fill(stage)
    stage.hdr(False)
    plain(stage)
    recorder = stage.client()
    recorder('watch', MONITOR, '80', '40', '20', '20')
    stage.wait(lambda: recorder.take(f'watch {MONITOR} ff0000'), lambda: recorder.events)
    wire = Wire(stage)
    for step in ('bind o wl_output', 'bind m zwlr_gamma_control_manager_v1', 'm.get_gamma_control g o', 'expect g.gamma_size $steps',
                 'bind c wp_color_manager_v1', 'bind powers zwlr_output_power_manager_v1', 'powers.get_output_power p o'):
        wire(*step.split())
    steps = int(wire.kept['$steps'])

    def table(*ends):
        file = os.memfd_create('table')
        os.write(file, b''.join(round(65535 * end * (i / (steps - 1)) ** BEND).to_bytes(2, 'little') for end in ends for i in range(steps)))
        wire('g.set_gamma', str(file))

    def kernel(signal, has):
        stage.until(lambda: (stage.last()[0], stage.last()[6]) == (signal, has), lambda: f'{signal} {has}: {stage.last()}')

    def lit(ends):
        kernel('hdr', 'none')
        for x, y, color in PLACES:
            stage.lit(x, y, color, ends)
            assert (seen := stage.look(MONITOR, x, y, 20, 20)) == color, f'the night light in a picture, {color}: {seen}'
    warm, warmer = (1, .8, .5), (.9, .6, .2)
    table(*warm)
    kernel('sdr', 'table')
    plain(stage)
    for _ in range(2):
        stage.hdr(True)
        lit(warm)
        table(*warmer)
        lit(warmer)
        table(*warm)
        lit(warm)
        stage.hdr(False)
        kernel('sdr', 'table')
        plain(stage)
    assert not recorder.events, f'the recording: {recorder.events}'
    recorder.kill()

    Path(stage.env['HDR_REFUSE']).touch()
    stage.hdr(True)
    stage.until(lambda: 'HEADLESS-1 rejected HDR' in stage.log.read_text(), 'the refusal in the log')
    stage.still()
    kernel('sdr', 'table')
    Path(stage.env['HDR_REFUSE']).unlink()
    stage.hdr(False), stage.hdr(True)
    lit(warm)
    for mode in '0', '1':
        wire('p.set_mode', mode), wire('expect', 'p.mode', mode)
    lit(warm)
    wire('g.destroy')
    lit(None)

    # A fullscreen window goes through the pass too, and its light above white has what the table does to white
    draw = film(stage, wire)
    wire('m.get_gamma_control', 'g', 'o')
    table(*warm)
    stage.until(lambda: stage.last()[:2] == ['hdr', 'XB30'], stage.last)
    wire.buffer('bright', '1280', '720', 'ffc0c0c0')
    for step in 'attach bright 0 0', 'damage 0 0 1280 720', 'commit':
        wire(*f'film.{step}'.split())
    stage.still()
    nits = nits_of(770) / 203
    want = signal_of('ffffff', 203 * nits, warm)
    stage.until(lambda: all(abs(g - w) <= 3 for g, w in zip(stage.ten(600, 300), want)), lambda: f'light: {stage.ten(600, 300)}, not {want}')
    wire('g.destroy')
    draw()
    stage.until(lambda: stage.last()[:2] == ['hdr', 'AR24'], stage.last)
    wire('m.get_gamma_control', 'g', 'o')
    table(*warm)
    stage.ipc('monitor', MONITOR, '--mirror', OTHER)
    kernel('sdr', 'table')
    stage.ipc('monitor', MONITOR, '--mirror', 'off')
    kernel('hdr', 'none')
    wire('g.destroy')
    stage.hdr(False)
    kernel('sdr', 'none')


def fresh(stage):
    """New memory for light holds no numbers, and an edge that is drawn over it with a blend would be none either: all of the monitor is
    grey, also at the round corners, when HDR starts, with a new mode, with the zoom, which has a second picture, and after a reset."""
    stage.start('back')('layer', 'back', 'background', '0')
    stage.open('one'), stage.open('two')
    stage.move(1500, 700)
    want = signal_of(GREY)

    def other():
        """How many pixels of the monitor have another color."""
        path, *numbers = (stage.path/MONITOR).read_text().split()
        offset, stride, _, height = map(int, numbers)
        try:
            with open(path, 'rb') as memory:
                words = Counter(memoryview(os.pread(memory.fileno(), stride * height, offset)).cast('I'))
        except (OSError, TypeError):  # the next frame has other memory
            return -1
        return sum(count for word, count in words.items() if any(abs((word >> shift & 1023) - w) > 1 for shift, w in zip((0, 10, 20), want)))

    def grey(what):
        for _ in range(3):  # more than one buffer
            stage.named['one']('draw', 'one')
            stage.still()
            stage.until(lambda: stage.last()[:2] == ['hdr', 'XB30'], stage.last)
            assert (count := other()) == 0, f'{what}: {count} pixels are not grey'
            _, _, pixels = stage.capture(MONITOR)
            assert pixels == bytes.fromhex(GREY) * (len(pixels) // 3), f'{what}: a picture is not grey'
    stage.hdr(True)
    grey('HDR on')
    stage.ipc('monitor', MONITOR, '--mode', '1920x1080')
    stage.move(2500, 700)  # the other monitor is there now
    grey('a new mode')
    # Half of this glass shows the other monitor, which has no HDR
    stage.start('beside')
    stage.ipc('monitor', OTHER, '--mode', '1280x1080', '-f')
    stage.named['beside']('layer', 'beside', 'background', '0')
    stage.move(3190, 700)
    stage.ipc('monitor', MONITOR, '--zoom', '2')
    grey('the zoom')
    for zoom in '2', '1':
        stage.ipc('monitor', MONITOR, '--zoom', zoom)
        resets = stage.log.read_text().count('GPU reset: renderer recreated')
        Path(stage.env['GPU_RESET']).write_text('0')
        stage.named['one']('draw', 'one')
        stage.until(lambda: stage.log.read_text().count('GPU reset: renderer recreated') == resets + 1, 'the new renderer')
        grey(f'a reset with zoom {zoom}')


def main(part):
    if part == 'window':
        with Lit() as stage:  # what main offers
            wire = Wire(stage)
            wire('bind', 'c', 'wp_color_manager_v1')
            wire('expect', 'c.done')
            wire('none', 'c.supported_tf_named', PQ), wire('none', 'c.supported_primaries_named', BT2020), wire('none', 'c.supported_feature', MASTERING)
    with Lit(CORNERS if part == 'fresh' else CONFIG + (f'config_for("unknown:unknown:{MONITOR}", "hdr", true)\n' if part in ('window', 'inside', 'night') else '')) as stage:
        globals()[part](stage)


main(sys.argv[1])
