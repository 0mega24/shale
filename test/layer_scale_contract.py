#!/usr/bin/env python3
"""shale-3me: in the scale open animation of a layer surface, its subsurface scales with it from its own
place and size, and at the end both are at their own size."""
import os
from pathlib import Path
import subprocess
import tempfile
from desktop_session import capture, headless_env, start_shale, wait_until, write_config

PARENT, CHILD = bytes((0x20, 0x48, 0x60)), bytes((0, 255, 0))


def boxes(env, path=None):
    """The (left, top, right, bottom) of the layer surface and of its subsurface on the screen."""
    width, height, pixels = capture(env, path=path)
    found = []
    for colors in ((PARENT, CHILD), (CHILD,)):
        at = [(x, y) for y in range(height) for x in range(width)
              if pixels[(o := (y * width + x) * 3):o + 3] in colors]
        found.append((min(x for x, _ in at), min(y for _, y in at), max(x for x, _ in at) + 1, max(y for _, y in at) + 1) if at else None)
    return found


with tempfile.TemporaryDirectory(prefix='shale-layer-') as runtime:
    env = headless_env(runtime, WLR_HEADLESS_OUTPUTS='1', SHALE_LAYER_HEIGHT='200', SHALE_LAYER_SUBSURFACE='1')
    # Slow and linear, so that a capture is in the animation also on a busy machine.
    write_config(env, 'profile("slow", {open={duration_ms=4000, curve="linear", tracks={"scale"}, scale_from=0.5}})\n'
                      'config("animation.layer.shale-layer-smoke", "slow")\nconfig("xwayland.enabled", "false")\n')
    pictures = Path(os.environ.get('SHALE_PICTURES', runtime))
    server = start_shale(env, Path(runtime, 'shale.log'))
    client = subprocess.Popen([env['LAYER_SHELL_CLIENT_BIN']], env=env, stdout=subprocess.DEVNULL)
    try:
        parent, child = wait_until(lambda: (now := boxes(env, pictures / 'animating.ppm'))[1] and now, desc='the layer surface')
        scale = 1 - 2 * parent[0] / 1280
        assert .5 <= scale < .95, f'not in the animation: {parent}'
        want = [parent[i % 2] + at * scale for i, at in enumerate((320, 80, 640, 140))]
        assert all(abs(a - b) <= 3 for a, b in zip(child, want)), f'at scale {scale:.2f} the subsurface is at {child}, want {want}'
        rest = [(0, 0, 1280, 200), (320, 80, 640, 140)]
        wait_until(lambda: boxes(env, pictures / 'rest.ppm') == rest, desc=lambda: f'{rest} at the end, last {boxes(env)}')
    finally:
        client.kill()
        client.wait()
        server.terminate()
        server.wait(10)
print('layer scale OK')
