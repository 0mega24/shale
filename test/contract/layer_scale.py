#!/usr/bin/env python3
"""shale-3me: in the scale open animation of a layer surface, its subsurface scales with it from its own
place and size, and at the end both are at their own size."""
import os
from pathlib import Path
import subprocess
import tempfile
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import capture, headless_env, start_shale, wait_until, write_config  # noqa: E402

PARENT, CHILD = bytes((0x20, 0x48, 0x60)), bytes((0, 255, 0))


def boxes(env, path=None):
    """The (left, top, right, bottom) of the layer surface and of its subsurface on the monitor."""
    width, height, pixels = capture(env, path=path)
    found = []
    for colors in ((PARENT, CHILD), (CHILD,)):
        at = [(x, y) for y in range(height) for x in range(width)
              if pixels[(o := (y * width + x) * 3):o + 3] in colors]
        found.append((min(x for x, _ in at), min(y for _, y in at), max(x for x, _ in at) + 1, max(y for _, y in at) + 1) if at else None)
    return found


with tempfile.TemporaryDirectory(prefix='shale-layer-') as runtime:
    env = headless_env(runtime, WLR_HEADLESS_OUTPUTS='1', SHALE_LAYER_HEIGHT='200', SHALE_LAYER_SUBSURFACE='1')
    # One animation that no machine is slow enough to see the end of, and one that ends at once.
    write_config(env, ''.join('profile("%s", {open={duration_ms=%d, curve="linear", tracks={"scale"}, scale_from=0.5}})\n' % row
                              for row in (('endless', 3600000), ('short', 100))) +
                 'config("animation.layer.shale-layer-smoke", "endless")\nconfig("xwayland.enabled", "false")\n')
    pictures = Path(os.environ.get('SHALE_PICTURES', runtime))
    server = start_shale(env, Path(runtime, 'shale.log'))
    client = subprocess.Popen([env['LAYER_SHELL_CLIENT_BIN']], env=env, stdout=subprocess.DEVNULL)
    try:
        parent, child = wait_until(lambda: (now := boxes(env, pictures / 'animating.ppm'))[1] and now, desc='the layer surface')
        scale = 1 - 2 * parent[0] / 1280
        assert .49 <= scale < .6, f'not in the animation: {parent}'
        want = [parent[i % 2] + at * scale for i, at in enumerate((320, 80, 640, 140))]
        assert all(abs(a - b) <= 3 for a, b in zip(child, want)), f'at scale {scale:.2f} the subsurface is at {child}, want {want}'
        client.kill()
        client.wait()
        subprocess.run([env['SHALEC_BIN'], 'config', 'animation.layer.shale-layer-smoke', 'short'], env=env, check=True)
        client = subprocess.Popen([env['LAYER_SHELL_CLIENT_BIN']], env=env, stdout=subprocess.DEVNULL)
        rest = [(0, 0, 1280, 200), (320, 80, 640, 140)]
        wait_until(lambda: boxes(env, pictures / 'rest.ppm') == rest, desc=lambda: f'{rest} at the end, last {boxes(env)}')
    finally:
        client.kill()
        client.wait()
        server.terminate()
        server.wait(10)
print('layer scale OK')
