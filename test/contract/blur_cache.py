#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The blur of the background is drawn once and kept (shale-9nc.16, shale-tzy.1.21): what changes it draws it again, and
nothing else does. While no window needs it, it is off (shale-04bn)."""
import os
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import Stage  # noqa: E402
from wire import Wire  # noqa: E402

SMALL = 8 * 16  # what `blink` changes
CONFIG = '''workspace("home", {"HEADLESS-1"}) workspace("away", {"HEADLESS-1"})
config("blur.enabled", true)
for _, name in ipairs{"a", "c"} do rule(name, {blur = true}) end
rule("c", {workspace = "away"})
'''


class Blur(Stage):
    def counts(self):
        blur, nodes = self.query('--blur'), self.query('--blur')['nodes']
        return {'rebuilds': blur['outputs'][0]['background_rebuilds'], 'damage': self.query('--perf')['damage_px'],
                **{kind: sum(node['frames'][kind] for node in nodes) for kind in ('live', 'cached')}}

    def clean(self):
        """In one answer: a cache that is off is not dirty."""
        output = self.query('--blur')['outputs'][0]
        return output['background_cache'] and not output['background_dirty']

    def adds(self, act):
        self.still()
        before = self.counts()
        act()
        self.still()
        return {key: value - before[key] for key, value in self.counts().items()}

    def draws(self, client, verb, name):
        """20 frames with a new content of this surface."""
        def act():
            for _ in range(20):
                client(verb, name)
                self.wait(lambda: client.take(f'frame {name}'), f'a frame of {name}')
        return self.adds(act)

    def rebuilds(self, steps):
        return self.adds(lambda: self.do(steps))['rebuilds']

    def blurred(self):
        nodes = [node for node in self.query('--blur')['nodes'] if node['kind'] == 'window']
        return self.query('--perf')['blur_nodes_active'], len(nodes)


def main():
    with Blur(CONFIG, WLR_HEADLESS_OUTPUTS='1') as stage:
        a = stage.open('a')
        stage.do('a: alpha a clear; a: draw a')  # so what is below it is seen
        stage.wait(lambda: a.take('frame a'), 'its first frame')
        stage.until(lambda: stage.blurred() == (1, 1), lambda: f'one window with a blur: {stage.blurred()}')
        got = stage.draws(a, 'blink', 'a')
        assert got['cached'] >= 20 and got | {'cached': 0} == {'rebuilds': 0, 'damage': 20 * SMALL, 'live': 0, 'cached': 0}, \
            f'new content of a tiled window: {got}'

        wire = Wire(stage)
        wire.bar('b', layer='1')
        stage.until(stage.clean, 'the blur of the background with a bar')

        def commits():
            for _ in range(50):
                wire('b.commit')
        assert (got := stage.adds(commits)['rebuilds']) == 0, f'50 commits without a change: {got}'
        wire.buffer('new', '1280', '40')

        def commit():
            for step in ('b.attach new 0 0', 'b.damage 0 0 1280 40', 'b.commit'):
                wire(*step.split())
        assert (got := stage.adds(commit)['rebuilds']) == 1, f'a new buffer: {got}'
        # A new surface changes the background itself, so only its end shows that a bar that moves does (shale-45q).
        bar = stage.start('bar')
        bar('layer', 'bar', 'top', '32')
        assert stage.rebuilds('bar: close bar') > 0, 'the bar below moved'
        wire.close()

        bar('layer', 'back', 'bottom', '0')
        for verb in 'blink', 'draw':
            got = stage.draws(bar, verb, 'back')
            assert got['rebuilds'] >= 1 and got['live'] == 0, f'{verb} in a layer below the window: {got}'
        # No window needs the background: a small change stays small. The first frame that needs it draws it again.
        for what, off, on in (('blur is off', 'ipc config blur.enabled false', 'ipc config blur.enabled true'),
                              ('a floating window blurs what is below it', 'node a -t floating; bar: open b; bar: alpha b clear; bar: draw b', 'node a -t tiled')):
            stage.do(off)
            got = stage.draws(bar, 'blink', 'back')
            assert (got['rebuilds'], got['damage']) == (0, 20 * SMALL), f'{what}: {got}'
            assert (got := stage.rebuilds(on)) == 1, f'{on}: {got}'
        stage.do('node a -t floating; ipc rule -a back blur=on blur_xray=on')
        got = stage.draws(bar, 'blink', 'back')
        assert got['rebuilds'] >= 1, f'the blur of the layer itself needs it: {got}'
        bar('close', 'back')

        # Also one that opened there (shale-9nc.9)
        stage.do('ipc subspace -f away')
        stage.until(lambda: stage.blurred() == (0, 0), lambda: f'none on a hidden workspace: {stage.blurred()}')
        stage.do('ipc subspace -f home; bar: open c')
        stage.do('node a -w away')
        assert stage.blurred() == (0, 0), stage.blurred()


def neighbour():
    """At a scale that does not divide the monitor the next one reaches into its last column. Its background is not taken (shale-ihjz.12)."""
    with Blur(CONFIG + 'workspace("side", {"HEADLESS-2"}) rule("d", {blur = true, workspace = "side"})\nconfig("blur.noise", 0)\n') as stage:
        stage.do('ipc monitor HEADLESS-1 --scale 1.1; ipc monitor HEADLESS-1 -f')
        back = stage.start('back')
        back('layer', 'back', 'bottom', '0')
        back('blink', 'back')  # white at 40,40, 8x16
        a = stage.open('a')
        stage.do('a: alpha a clear; a: draw a')

        def glass():
            stage.still()
            return [stage.look('HEADLESS-1', x, 46, 2, 2) for x in (10, 30, 36, 44, 52)]
        before = glass()
        assert len(set(before)) > 2, f'the mark through the glass: {before}'
        d = stage.start('d')
        d('open', 'd')
        d('alpha', 'd', 'clear')
        d('draw', 'd')
        for _ in range(2):  # the glass is drawn again
            back('blink', 'back')
            stage.still()
        assert (got := glass()) == before, f'with a glass on the next monitor: {got}, not {before}'

        # No window here has a blur, and the one there is not drawn here, so nothing waits for it: a recorder gets no change
        stage.do('a: close a; ipc monitor HEADLESS-1 --scale 1.75; node d -t fullscreen')

        def at_rest(what):
            recorder = subprocess.Popen([os.environ['SCREENCOPY_CLIENT_BIN'], 'HEADLESS-1', '--damage', '--frames', '100000', '0'],
                                        env=stage.env, stdout=subprocess.PIPE)
            recorder.stdout.readline()  # its first picture
            frames = []
            for _ in range(4):
                frames.append(stage.query('--perf')['monitors']['HEADLESS-1']['frames_rendered'])
                time.sleep(.5)
            recorder.kill()
            recorder.wait()
            assert frames[-1] - frames[1] <= 1, f'{what}: a monitor at rest draws while it is recorded: {frames} frames, each half second'
        at_rest('a blur on the next monitor')

        # A floating one with a tile below it, under a fullscreen window: what hangs over the edge is seen, and that is not on this monitor
        stage.do('ipc monitor HEADLESS-1 --scale 1.25; ipc monitor HEADLESS-1 -f; open tile; open full')
        a('open', 'a')
        stage.wait(lambda: 'a' in stage.windows(), 'a')
        stage.do('a: alpha a clear; a: draw a; node full -t fullscreen; node a -t floating')
        stage.settle()
        stage.do(f'node a -v {-20 - stage.windows()["a"]["box"]["x"]} 0')
        stage.settle()
        stage.still()
        at_rest('a blur that hangs over the edge')


main()
neighbour()
