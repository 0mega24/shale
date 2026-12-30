#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A tile ends at the edge of its monitor with its shadow, at rest and in each frame in which it moves or grows: no pixel
of it is on the monitor beside it. A floating window can lie over both, also while it changes."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import pixels_of  # noqa: E402
from stage import Stage  # noqa: E402

LEFT, RIGHT = 'HEADLESS-1', 'HEADLESS-2'
SLOW = 1200
# geometry has the default curve, which goes over its end and comes back.
CONFIG = f'''config{{["corner.radius"] = 0, ["shadow.enabled"] = true, ["shadow.color"] = "#FFFFFFFF", ["shadow.blur_sigma"] = 20}}
workspace("one", {{"{LEFT}"}}) workspace("side", {{"{RIGHT}"}})
animation("slow", {{geometry = {{tracks = {{"scale"}}, duration_ms = {SLOW}}}}})
'''
# The monitor of the windows, what is there before, what starts to move, and the setting beside it.
ROWS = [
    ('a window opens', LEFT, 'open a', 'open b'),
    ('and closes', LEFT, 'open a; open b', 'close b'),
    ('a window opens on the right', RIGHT, 'open a', 'open b; node b -v west'),
    ('and closes on the right', RIGHT, 'open a; open b', 'close a'),
    ('the monitor at the left grows', RIGHT, f'ipc monitor {LEFT} --scale 2; open a; open b', f'ipc monitor {LEFT} --scale 1'),
    ('it turns', RIGHT, 'open a; open b', f'ipc monitor {LEFT} --transform 90'),
    ('a row becomes tiles', RIGHT, 'ipc subspace -l columns; open a; open b; open c', 'ipc subspace -l tree'),
    ('tiles become a row', RIGHT, 'open a; open b; open c', 'ipc subspace -l columns'),
    ('a window comes from the other monitor', RIGHT, f'open a; ipc monitor -f {LEFT}; open b', 'node b -w side'),
]


class Edge(Stage):
    def close(self, name):
        self.named[name]('close', name)
        self.wait(lambda: name not in self.windows(), f'the end of {name}')


def main():
    wrong = []
    with Edge(CONFIG, WLR_HEADLESS_OUTPUTS='2') as stage:
        def lit(monitor):
            frame = stage.capture(monitor)
            return frame[0] * frame[1] - pixels_of(frame, '000000')

        def looks(monitor, start):
            stage.do(f'ipc config animation.profile slow; {start}')
            end, seen = time.monotonic() + SLOW / 1000 + .1, []
            while time.monotonic() < end:
                seen.append(lit(monitor))
            stage.still()
            return [*seen, lit(monitor)]

        for what, monitor, before, start in ROWS:
            other = LEFT if monitor == RIGHT else RIGHT
            stage.do(f'ipc config animation.profile none; ipc monitor -f {monitor}; {before}; still')
            stage.move(1280 + 600 if monitor == RIGHT else 600, 300)
            seen = looks(other, start)
            stage.do(f'ipc config animation.profile none; ipc monitor {LEFT} --scale 1 --transform normal; ipc subspace -l tree')
            for name in list(stage.windows()):
                stage.close(name)
            print(f'{what}: {len(seen)} looks', flush=True)
            if any(seen):
                wrong.append(f'{what}: pixels on the other monitor: {seen}')
        stage.do(f'ipc monitor -f {LEFT}; open a; node a -t floating; node a -v 500 0; still')
        seen = looks(RIGHT, 'node a -z bottom 0 100')
        if not all(seen):
            wrong.append(f'a floating window over both: pixels on the other monitor: {seen}')
    assert not wrong, '\n'.join(wrong)


main()
