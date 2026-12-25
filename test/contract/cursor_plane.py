#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The pointer has its own plane on a card like NVIDIA, whose plane takes only what the renderer cannot draw (shale-ihjz.7,
test/support/linear_cursor.c). Its picture is right on turned and scaled monitors, a move draws no frame, and a busy GPU stops
nothing."""
import os
import struct
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session, write_cursor_theme  # noqa: E402

MONITOR, SIZE = 'HEADLESS-1', 24
COLORS = (0xffff0000, 0xff00ff00, 0xff0000ff, 0x80404040)
# From a place on the plane, seen from the hot spot, to the one in the picture of the theme
BACK = {'normal': lambda x, y: (x, y), '90': lambda x, y: (-y, x), '180': lambda x, y: (-x, -y), '270': lambda x, y: (y, -x)}


def hot(size):
    return size // 4, size // 3


def wanted(size, transform, width, height, x, y):
    """The pixels of the plane, when its hot spot is at x, y."""
    def color(column, row):
        dx, dy = BACK[transform](column + .5 - x, row + .5 - y)
        px, py = dx + hot(size)[0], dy + hot(size)[1]
        return COLORS[(px > size / 2) + 2 * (py > size / 2)] if 0 < px < size and 0 < py < size else 0
    return [color(column, row) for row in range(height) for column in range(width)]


def main():
    env = {'LD_PRELOAD': os.environ['LINEAR_CURSOR_SO'] + ':' + os.environ['GPU_RESET_SO'], 'WLR_HEADLESS_OUTPUTS': '1'}
    session = Session(f'config("cursor.theme", "squares") config("cursor.size", {SIZE}) config("zoom.max", 2)', **env)
    plane = Path(session.env.setdefault('CURSOR_PLANE', str(session.path/'plane')))
    reset = Path(session.env.setdefault('GPU_RESET', str(session.path/'reset')))
    write_cursor_theme(session.path/'data/icons/squares/cursors', (SIZE, SIZE * 3 // 2, SIZE * 2), COLORS, hot)
    with session:
        hand = session.client()

        def move(x, y):
            hand('pointer', str(x), str(y), '1280', '720')
            hand('sync')

        def shown():
            """The hot spot and the pixels, or None without a pointer on the plane."""
            data = plane.read_bytes() if plane.exists() else b''
            if not data:
                return None
            head, pixels = data.split(b'\n', 1)
            return tuple(map(int, head.split())), list(struct.unpack(f'<{len(pixels) // 4}I', pixels))

        def still():
            """The pixels drawn so far, when no more frames come."""
            last = None
            while last != (last := [session.query('--perf')[key] for key in ('frames', 'damage_px')]):
                time.sleep(.1)
            return last[1]

        def shows(size, transform, what):
            """The plane gets the picture of this size."""
            still()
            got = shown()
            assert got and got[1] == wanted(size, transform, *got[0]), f'{what}: ' + ('another picture' if got else 'no pointer on the plane')

        def drawn():
            """The pixels that 20 moves draw. The number of frames also has those that only move the plane."""
            before = still()
            for i in range(20):
                move(300 + 10 * i, 300)
            return still() - before

        move(100, 100)
        for scale in 1, 1.5, 2:
            for transform in BACK:
                session.ipc('monitor', MONITOR, '--scale', scale, '--transform', transform)
                move(200, 200)
                shows(int(SIZE * scale), transform, f'scale {scale}, {transform}')
        session.ipc('monitor', MONITOR, '--scale', 1, '--transform', 'normal')
        shows(SIZE, 'normal', 'scale 1')

        # A busy GPU: the old picture stays, at the place of the pointer, and then the newest one comes
        busy = Path(f'{plane}.busy')
        os.mkfifo(busy)
        for scale in 2, 1.5:
            session.ipc('monitor', MONITOR, '--scale', scale)
            still()
            (*_, x, y), pixels = shown()
            assert (x, y) == hot(int(SIZE * scale)) and pixels == wanted(SIZE, 'normal', 64, 64, x, y), f'busy, scale {scale}: not the old picture'
        done = os.open(busy, os.O_RDWR)
        busy.unlink()
        os.write(done, b'1')
        shows(SIZE * 3 // 2, 'normal', 'after the busy time')

        # A reset of the GPU takes a copy that is under way: the picture does not wait for it (shale-n3o7)
        os.mkfifo(busy)
        session.ipc('monitor', MONITOR, '--scale', 2)
        still()
        assert shown()[1] == wanted(SIZE * 3 // 2, 'normal', *shown()[0]), 'no copy is under way'
        busy.unlink()
        reset.write_text('0')
        session.ipc('monitor', MONITOR, '--scale', 1.5)
        session.wait(lambda: 'a new renderer after a reset' in session.log.read_text(), 'the new renderer')
        shows(SIZE * 3 // 2, 'normal', 'after a reset of the GPU')
        session.ipc('monitor', MONITOR, '--scale', 2)
        shows(SIZE * 2, 'normal', 'the next picture after the reset')
        session.ipc('monitor', MONITOR, '--scale', 1)
        assert (got := drawn()) == 0, f'20 moves draw {got} pixels'
        session.ipc('monitor', MONITOR, '--zoom', 2)
        assert drawn() and shown() is None, 'zoom: the pointer is not a part of the picture'
        session.ipc('monitor', MONITOR, '--zoom', 'off')
        session.ipc('monitor', MONITOR, '--scale', 2)  # wlroots looks at the plane again with the next picture
        shows(SIZE * 2, 'normal', 'after the zoom')
        assert (got := drawn()) == 0, f'after the zoom 20 moves draw {got} pixels'


main()
