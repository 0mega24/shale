#!/usr/bin/env python3
"""shale-2cc.3: with the Overview open, the card of a window on screen follows what its client draws, also
when the client draws in a subsurface or the Overview covers the window. A hidden client gets no frames, and
without a change shale draws nothing."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time
from desktop_session import capture, headless_env, start_shale, wait_until, write_config

COLORS = ('ff0000', '00ff00', '0000ff')
# name: surface that the client paints, backdrop, is the window on screen
CASES = {
    'root': ('root', '#000000A0', True),
    'subsurface': ('sub', '#000000A0', True),
    'covered': ('root', '#000000FF', True),
    'hidden': ('root', '#000000A0', False),
}


def run(name, target, dim, shown):
    with tempfile.TemporaryDirectory(prefix='shale-live-') as runtime:
        env = headless_env(runtime, WLR_HEADLESS_OUTPUTS='1', SHALE_HEADLESS_PAINT='1', SHALE_HEADLESS_COLOR='ffff00')
        write_config(env, f'config("overview.dim_color", "{dim}")\nconfig("xwayland.enabled", "false")\n')
        server = start_shale(env, Path(runtime, 'shale.log'))
        client = None
        log = Path(runtime, 'client.log')
        try:
            def shalec(*args):
                return subprocess.check_output([env['SHALEC_BIN'], *args], env=env)

            def frames():
                return json.loads(shalec('query', '--perf'))['frames_rendered']

            def idle():
                before = frames()
                time.sleep(1)
                assert frames() == before, f'{frames() - before} frames in 1 s without a change'

            def card(color):
                """Pixels of this color at full brightness: the window behind the backdrop is darker."""
                data = capture(env, path=os.environ.get('SHALE_PICTURES') and f"{os.environ['SHALE_PICTURES']}/{name}-{color}.ppm")[2]
                rgb = bytes.fromhex(color)
                return sum(data[i:i + 3] == rgb for i in range(0, len(data), 3))

            with log.open('w') as out:
                client = subprocess.Popen([env['HEADLESS_CLIENT_BIN']], env=env, stdin=subprocess.PIPE, stdout=out, text=True)
            wait_until(lambda: 'ready' in log.read_text(), desc='the window')
            if not shown:
                shalec('monitor', '-a', 'other')
                shalec('desktop', '-f', 'other')
            shalec('overview', 'open', '--mode', 'activities')
            wait_until(lambda: card('ffff00') > 1000, desc='the card')
            time.sleep(.5)  # the open animation has no observable end
            idle()
            for color in COLORS:
                client.stdin.write(f'{target} {color}\n')
                client.stdin.flush()
                if not shown:
                    time.sleep(1)
                    assert 'painted' not in log.read_text(), 'a hidden client got a frame'
                    return
                wait_until(lambda: card(color) > 1000, 3, f'{color} on the card')
                wait_until(lambda: f'painted {color}' in log.read_text(), 3, f'the frame callback of {color}')
            time.sleep(.1)
            idle()
        finally:
            if client:
                client.kill()
                client.wait()
            server.terminate()
            server.wait(10)


def result(name):
    try:
        run(name, *CASES[name])
    except AssertionError as error:
        return f'{name}: {error}'


with ThreadPoolExecutor() as pool:
    failed = [error for error in pool.map(result, CASES) if error]
assert not failed, '\n'.join(failed)
print('overview live OK')
