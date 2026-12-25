#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A rule or a setting that changes while a bar is mapped reaches the bar at once. In the scale animation of a layer
surface its subsurface scales with it, from its own place and size, and at the end both have their own (shale-3me)."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import Stage  # noqa: E402
from wire import Wire  # noqa: E402

# The command, and the blur of the bar after it: whether it is of the background only, or None for no blur.
STEPS = [
    ('rule -a bar blur=true', False),
    ('config blur.xray true', True),
    ('config blur.enabled false', None),
    ('config blur.enabled true', True),
    ('rule -r all', None),
    ('rule -a bar blur=true blur_xray=false', False),
    ('rule -r all', None),
    ('rule -a bar blur=false', None),
    ('rule -a * blur=true', None),  # slurp stays clear when all others have blur
]
PARENT, CHILD = bytes((0x20, 0x48, 0x60)), bytes((0, 255, 0))
# One animation that no machine is slow enough to see the end of, and one that ends at once.
CONFIG = 'config("blur.enabled", true)\nconfig("blur.xray", false)\n' + ''.join(
    f'profile("{name}", {{open = {{duration_ms = {ms}, curve = "linear", tracks = {{"scale"}}, scale_from = 0.5}}}})\n'
    f'config("animation.layer.{name}", "{name}")\n' for name, ms in (('endless', 3600000), ('short', 100)))


class Bar(Wire):
    def show(self, name, width='320', height='200'):
        """With a subsurface of 320x60 at 320,80, whose buffer has twice that size."""
        if name != 'child':
            self.surface('child')
            self.bind('parts', 'wl_subcompositor')
            self.buffer('child.buffer', '640', '120', 'ff00ff00')
            for step in ('parts.get_subsurface part child ' + name, 'part.set_position 320 80', 'child.set_buffer_scale 2',
                         'child.attach child.buffer 0 0', 'child.damage 0 0 320 60', 'child.commit'):
                self(*step.split())
        super().show(name, width, height)

    def buffer(self, name, width, height, color='ff204860'):
        super().buffer(name, width, height, color)


def boxes(stage):
    """The (left, top, right, bottom) of the layer surface and of its subsurface on the monitor."""
    width, _, pixels = stage.capture('HEADLESS-1')
    found = []
    for colors in (PARENT, CHILD), (CHILD,):
        at = [divmod(i // 3, width) for i in range(0, len(pixels), 3) if pixels[i:i + 3] in colors]
        columns = [x for _, x in at] or [0]
        found.append((min(columns), at[0][0], max(columns) + 1, at[-1][0] + 1) if at else None)
    return found


with Stage(CONFIG) as stage:
    client = stage.client()
    client('layer', 'bar', 'top', '32')
    wrong = []

    def blur():
        return [node for node in stage.query('--blur')['nodes'] if node['kind'] == 'layer']
    for command, want in STEPS:
        stage.ipc(*command.split())
        if [node['bottom_layer_only'] for node in blur()] != [want] * (want is not None):
            wrong.append(f'{command}: {blur()}')
    # A layer has its own strength, not above that of the kernel; what is no strength leaves the global one.
    for text, want in (('3', 0.3), ('0', 0.0), ('12', 1.0), ('soft', 1.0), ('-1', 1.0)):
        stage.ipc('rule', '-r', 'all')
        stage.ipc('rule', '-a', 'bar', 'blur=true', f'blur_strength={text}')
        if [node['strength'] for node in blur()] != [want]:
            wrong.append(f'blur_strength={text}: {blur()}')
    client('close', 'bar')

    wire = Bar(stage)
    wire.bar('endless', '200')
    stage.move(1900, 600)
    stage.until(lambda: boxes(stage)[1], 'the layer surface')
    parent, child = boxes(stage)
    scale = 1 - 2 * parent[0] / 1280
    want = [parent[i % 2] + at * scale for i, at in enumerate((320, 80, 640, 140))]
    if not .49 <= scale < .6 or any(abs(a - b) > 3 for a, b in zip(child, want)):
        wrong.append(f'at the scale {scale:.2f} of {parent} the subsurface is at {child}, not {want}')
    wire.close()
    wire = Bar(stage)
    wire.bar('short', '200')
    rest = [(0, 0, 1280, 200), (320, 80, 640, 140)]
    stage.until(lambda: boxes(stage) == rest, lambda: f'{rest} at the end, not {boxes(stage)}')
    assert not wrong, '\n' + '\n'.join(wrong)
