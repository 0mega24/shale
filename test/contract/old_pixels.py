#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""No pixel of what was there before stays on a monitor, at any scale. After a switch the memory of the
monitor is bit for bit that of the same windows drawn into a new buffer, also when a client draws the same again,
around a small fullscreen window, and beside a column that ends at the edge of its subspace."""
import itertools
import os
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import share  # noqa: E402
from stage import Stage  # noqa: E402

LEFT, RIGHT = 'HEADLESS-1', 'HEADLESS-2'
# They round differently: less than a pixel for each unit of the layout, whole pixels, quarters that divide the monitor, and a
# fraction that does not divide it and that no float has.
SCALES = '0.75', '1', '1.25', '1.333'
# The turn, the corner radius, the border and the gap. The turn comes after all of these, so two rows have it.
SHAPES = [*itertools.product(['normal'], (0, 13), ((0, 1), (1, 1), (2, 0))), ('90', 0, (0, 1)), ('90', 13, (2, 0))]
WIDTH, HEIGHT = 1280, 720
ROUNDS = 3  # a monitor has more than one buffer
CONFIG = f'''config{{["animation.profile"] = "none", unfocused_border_color = "#a0a0a0", focused_border_color = "#a0a0a0"}}
workspace("new", {{"{LEFT}"}}) workspace("old", {{"{LEFT}"}}) workspace("small", {{"{LEFT}"}}) workspace("beside", {{"{RIGHT}"}})
workspace("row", {{"{LEFT}"}}, {{"{RIGHT}", "{LEFT}"}}) config_for("row", "layout.default", "columns")
rule("p", {{state = "fullscreen"}}) rule("s", {{state = "fullscreen"}})
'''


class Glass(Stage):
    def __init__(self, *args, **env):
        super().__init__(*args, **env)
        self.watch_glass()

    def glass(self):
        """What the monitor shows, without the unused byte of each pixel."""
        while True:
            path, *numbers = (self.path/LEFT).read_text().split()
            offset, stride, width, height = map(int, numbers)
            try:
                with open(path, 'rb') as memory:
                    data = bytearray(os.pread(memory.fileno(), stride * height, offset))
            except OSError:  # there is a new one
                continue
            assert (stride, len(data)) == (width * 4, stride * height)
            data[3::4] = bytes(width * height)
            return width, bytes(data)

    def soon(self, right):
        """right() within a second. A frame takes some ms."""
        end = time.monotonic() + 1
        while not right():
            self.settle()
            if time.monotonic() > end:
                return right()  # one look can take that second
        return True

    def new_buffers(self):
        """The same picture, drawn into memory that has nothing."""
        for height in HEIGHT + 8, HEIGHT:
            self.ipc('monitor', LEFT, '--mode', f'{WIDTH}x{height}')
        assert self.soon(lambda: len(self.glass()[1]) == WIDTH * HEIGHT * 4), 'the monitor does not get its size back'
        self.still()
        return self.glass()


def differ(a, b):
    """How many pixels, the box around them and the first one."""
    width = a[0]
    at = [i // 4 for i in range(0, len(a[1]), 4) if a[1][i:i + 4] != b[1][i:i + 4]]
    if not at:
        return 'nothing differs now'
    xs, ys = [i % width for i in at], [i // width for i in at]
    first = at[0] * 4
    return (f'{len(at)} pixels in {min(xs)},{min(ys)} to {max(xs)},{max(ys)}, the first {a[1][first:first + 3][::-1].hex()} '
            f'and not {b[1][first:first + 3][::-1].hex()}')


def compare(stage, workspace, window, what):
    """The faults of this workspace after a switch from another one, and after its window has drawn the same again."""
    stage.ipc('workspace', '-a', workspace)
    whole = stage.new_buffers()
    for _ in range(ROUNDS):
        stage.ipc('workspace', '-a', 'old')
        assert stage.soon(lambda: stage.glass() != whole), 'the other workspace does not show'
        stage.settle()
        stage.ipc('workspace', '-a', workspace)
        if not stage.soon(lambda: stage.glass() == whole):
            yield f'{what}, after a switch: ' + differ(stage.glass(), whole)
            break
    for _ in range(ROUNDS):
        stage.named[window]('draw', window)
        stage.wait(lambda: stage.named[window].take(f'frame {window}'), 'the frame')
    if not stage.soon(lambda: stage.glass() == whole):
        yield f'{what}, drawn again: ' + differ(stage.glass(), whole)


def main(scales):
    wrong = []
    with Glass(CONFIG) as stage:
        stage.ipc('monitor', LEFT, '-f')
        for workspace, windows in ('new', 'ab'), ('small', 's'), ('old', 'p'):
            stage.ipc('workspace', '-a', workspace)
            for window in windows:
                stage.open(window, fixed=window == 's')
        stage.named['p']('blink', 'p')  # else it can look like the others
        # Without the second monitor both subspaces are side by side: y is over the edge between them, and z is small.
        stage.do(f'ipc workspace -a row; ipc monitor -f {RIGHT}; open z fixed; node z -t pseudo_tiled; ipc monitor -f {LEFT}; open x; open y; '
                 'node y -r 0.7; node x -f; monitors SIGHUP 1')
        shows = None
        for scale, (turn, corner, (border, gap)) in share(itertools.product(scales, SHAPES)):
            if shows != (scale, turn):
                shows = scale, turn
                stage.ipc('monitor', LEFT, '--scale', scale, '--transform', turn)
                wrong += compare(stage, 'small', 's', f'scale {scale}, {turn}, black around a small window')
            stage.border = border
            for key, value in ('corner.radius', corner), ('border_width', border), ('outer_gap', gap):
                stage.ipc('config', key, str(value))
            what = f'scale {scale}, {turn}, corner {corner}, border {border}, gap {gap}'
            wrong += compare(stage, 'new', 'a', what)
            # Only a buffer that fills its window gets the round corners, and the client draws widths in steps of 8.
            stage.ipc('workspace', '-a', 'row')
            stage.rest()
            stage.node('y', '-z', 'right', -((stage.windows()['y']['box']['width'] - 2 * border) % 8), 0)
            wrong += compare(stage, 'row', 'y', f'{what}, a column over the edge')
    assert not wrong, '\n'.join(['old pixels stay:', *wrong])


main(sys.argv[1].split(',') if len(sys.argv) > 1 else SCALES)
