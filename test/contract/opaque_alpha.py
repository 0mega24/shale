#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A client says that its window is opaque and leaves alpha at 0 in its pixels, as Minecraft does. The screen shows
its colors, the same as without alpha, up to the edge of the corners and after any number of frames (shale-n7aa). A
window that does not say so stays transparent, and one can say it of a part. On a GPU a row draws with EGL, and with SHALE_LINEAR=1 one more has a
linear buffer from outside of the GPU. Without a GPU they skip."""
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session, pixel  # noqa: E402

CASES = {  # without a border the client fills its place exactly, and only then it has the corners
    'square': 'border = false, corner = 0',
    'with corners': 'border = false, corner = 14',
    'with corners and opacity': 'border = false, corner = 14, opacity = 0.5',
    'with corners and blur': 'border = false, corner = 14, opacity = 0.9, blur = true',
    'larger than its place': 'corner = 14',
    'drawn by EGL': 'border = false, corner = 14',
}
if os.environ.get('SHALE_LINEAR'):
    CASES['a linear dmabuf'] = 'border = false, corner = 14'
RULES = ''.join('rule("w%d", {%s})\n' % case for case in enumerate(CASES.values()))

# With these two a window alone on its subspace has corners too.
CONFIG = 'config({borderless_monocle = false, gapless_monocle = false, ["blur.enabled"] = true})\n'

with Session(CONFIG + RULES, args=['-d']) as session:
    client = session.client()
    wrong = []

    def picture(window, name):
        for _ in range(4):  # each buffer of the screen gets it more than once
            client(*(['size', window, '2000', '1200'] if name == 'larger than its place' else ['draw', window]))
            session.wait(lambda: client.take(f'frame {window}'), 'the frame')
        return session.capture()

    client('layer', 'wallpaper', 'background', '0')
    for i, name in enumerate(CASES):
        window = f'w{i}'
        client('open', window)
        want = picture(window, name)
        gpu = name in ('drawn by EGL', 'a linear dmabuf')
        if gpu:
            client('gpu', window, *(['linear'] if 'linear' in name else []))
        client('alpha', window, 'opaque')
        opaque = picture(window, name)
        said = session.log.read_text(errors='replace').rpartition('alpha reads as 1: ')[2].split('\n')[0]
        if gpu and (client.take(f'no-dmabuf {window}') or ' dmabuf' not in said):
            print(f'{name}: SKIPPED, shale got no dmabuf from the client', flush=True)
            client('close', window)
            continue
        client('alpha', window, 'clear')
        clear = picture(window, name)
        client('alpha', window, 'opaque')
        again = picture(window, name)
        client('close', window)
        middle = [pixel(frame, 600, 600) for frame in (want, opaque, clear, again)]
        print(f'{name}: {middle}, {said}', flush=True)
        for what, frame in ('opaque', opaque), ('opaque again', again):
            if frame != want:
                differ = sum(a != b for a, b in zip(frame[2], want[2]))
                wrong.append(f'{name}, {what}: {differ} values differ from the window without alpha')
        if middle[2][0] <= middle[0][0]:
            wrong.append(f'{name}: the transparent window is not transparent')
    # Firefox says so for its new size before it has drawn all of it: what was there before must not stay (shale-bf9.10).
    client('open', 'w0')
    want = pixel(picture('w0', 'in part'), 600, 100)
    client('alpha', 'w0', 'part')
    got = pixel(picture('w0', 'in part'), 600, 100)
    print(f'opaque in part: {got}, not {want}', flush=True)
    if got != want:
        wrong.append(f'opaque in part: {got}, not {want}')
assert not wrong, '\n'.join(wrong)
print('opaque alpha OK')
