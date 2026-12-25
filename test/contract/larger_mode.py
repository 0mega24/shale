#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A monitor takes a larger mode, and lights up again after it was disabled, by each way that shale has. The shim
refuses what the kernel refuses: such a change without a buffer. The picture is the same after each way."""
import itertools
import os
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from wire import Wire  # noqa: E402

LEFT, RIGHT, THIRD = 'HEADLESS-1', 'HEADLESS-2', 'HEADLESS-3'
SMALL, LARGE = (1280, 720), (1920, 1080)
CONFIG = '''config("idle.power_fade_ms", 0) config("focused_border_color", "#FF4040") config("border_width", 5)
monitor("unknown:unknown:HEADLESS-1", {position = {0, 0}, transform = "%s", scale = %s%s})
monitor("unknown:unknown:HEADLESS-2", {position = {5000, 0}})
monitor("unknown:unknown:HEADLESS-3", {position = {9000, 0}, mode = "1920x1080"})
workspace("one", {"HEADLESS-1"}) workspace("two", {"HEADLESS-2"})
'''
TURNED, PLAIN = ('90', '1.5'), ('normal', '1')


def main():
    with Session(CONFIG % (*TURNED, ''), WLR_HEADLESS_OUTPUTS='2', LD_PRELOAD=os.environ['KERNEL_MODES_SO']) as session:
        client, wire = session.client(), Wire(session)
        session.ipc('subspace', '-f', 'one')
        client('open', 'a')
        for side, size in ('top', 40), ('right', 10), ('bottom', 24):
            session.ipc('config', '-m', LEFT, f'underscan.{side}', size)

        def mode(size, name=LEFT):
            session.ipc('monitor', name, '--mode', '{}x{}'.format(*size))

        def picture():
            client('draw', 'a')
            session.wait(lambda: client.take('frame a'), 'a frame')
            last = None
            while last != (last := session.capture(LEFT)):
                pass
            return last

        def reload(shape, more=''):
            (session.path/'config/shale/init.lua').write_text('config("animation.profile", "none")\n' + CONFIG % (*shape, more))
            session.signal(signal.SIGUSR1)

        def enable(on):
            session.ipc('monitor', LEFT, '--enabled', on)

        for step in 'bind o wl_output', 'bind m zwlr_output_power_manager_v1', 'm.get_output_power p o':
            wire(*step.split(' '))
        tools = itertools.count()

        def tool(*sets):
            """A new display tool: first its test, and then the same for real."""
            t = f't{next(tools)}'
            for step in f'bind {t} zwlr_output_manager_v1', f'expect {t}.head ${t}i', f'expect {t}.head ${t}h', f'expect {t}.done ${t}':
                wire(*step.split(' '))
            for word in 'test', 'apply':
                c = f'{t}{word}'
                wire(f'{t}.create_configuration', c, f'${t}')
                wire(f'{c}.enable_head', f'{c}i', f'${t}i')
                wire(f'{c}.enable_head', f'{c}h', f'${t}h')
                for name, *values in sets:
                    wire(f'{c}h.{name}', *values)
                wire(f'{c}.{word}')
                wire('expect', f'{c}.succeeded')

        def dark():
            wire('p.set_mode', '0'), wire('expect', 'p.mode', '0')
            mode(LARGE)
            wire('p.set_mode', '1'), wire('expect', 'p.mode', '1')

        big = ('set_custom_mode', *map(str, LARGE), '0')
        pictures = {}
        for shape in TURNED, PLAIN:
            reload(shape)
            for way, before, act in (
                    ('a command', lambda: mode(SMALL), lambda: mode(LARGE)),
                    ('a reload', lambda: mode(SMALL), lambda: reload(shape, ', mode = "1920x1080"')),
                    ('a display tool', lambda: (reload(shape), mode(SMALL)), lambda: tool(big)),
                    ('a dark monitor', lambda: mode(SMALL), dark),
                    ('off and on', lambda: enable('false'), lambda: enable('true')),
                    ('on with a larger mode', lambda: (mode(SMALL), enable('false')),
                     lambda: session.ipc('monitor', LEFT, '--enabled', 'true', '--mode', '1920x1080')),
                    ('on by a reload', lambda: enable('false'), lambda: reload(shape, ', enabled = true')),
                    ('on by a display tool', lambda: enable('false'), lambda: tool(('set_transform', '1' if shape is TURNED else '0'), ('set_scale', shape[1])))):
                before()
                act()
                session.ipc('subspace', '-f', 'one')
                now = picture()
                assert now[:2] in (LARGE, LARGE[::-1]) and any(now[2]), (shape, way, now[:2])
                assert now == pictures.setdefault(shape, now), f'{shape}, {way}: another picture'

        session.signal(signal.SIGUSR2)  # one is plugged in, and its line has a larger mode than it starts with
        assert next(m for m in session.state().monitors.values() if m['connector'] == THIRD)['box']['width'] == LARGE[0]

        # A mirror follows the new mode of its source, and its own.
        mode(SMALL), mode(SMALL, RIGHT)
        session.ipc('monitor', RIGHT, '--mirror', LEFT)
        mode(LARGE), mode(LARGE, RIGHT)
        now = picture()
        assert now[:2] == LARGE and any(now[2])

        def mirror():
            return session.query('--perf')['monitors'][RIGHT]
        shown = mirror()['mirror_frames']
        picture()  # the shim takes a frame only in the size of the mode
        session.wait(lambda: mirror()['mirror_showing'] and mirror()['mirror_frames'] > shown, 'a frame of the mirror')
        session.ipc('monitor', RIGHT, '--mirror', 'off')
        assert session.capture(RIGHT)[:2] == LARGE


main()
