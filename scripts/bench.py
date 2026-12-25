#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""What shale costs at rest and in each frame, in about a minute. `make bench` runs it on the release
build; docs/performance.md explains the numbers. A report, not a gate.

bench.py BUILD_DIR [BUILD_DIR]; two builds draw in turns, so other work on the machine hits both
bench.py --effects BUILD_DIR: what each effect costs the GPU"""
import contextlib
import itertools
import json
import math
import os
import statistics
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'test/support'))
from session import Session  # noqa: E402

IDLE_SECONDS = 60
TURNS = 12  # of each scene
DRAWS = 40  # in a turn
WINDOWS_PER_SUBSPACE = 5
CONFIG = 'config("blur.enabled", true)\nconfig("opacity.default", 0.9)\n'

PLAIN = {'border_width': 0}
OPACITY = {**PLAIN, 'opacity.default': .9}
OWNER = {'border_width': 2, 'corner.radius': 12, 'opacity.default': .9, 'blur.enabled': True}
EFFECTS = {
    'nothing': PLAIN,
    'border': {'border_width': 2},
    'corners': {**PLAIN, 'corner.radius': 12},
    'shadow': {**PLAIN, 'shadow.enabled': True},
    'dim': {**PLAIN, 'dim_unfocused.strength': .3},
    'opacity': OPACITY,
    'opacity, cached blur': {**OPACITY, 'blur.enabled': True, 'blur.xray': True},
    'opacity, live blur': {**OPACITY, 'blur.enabled': True},
    'all': {**OWNER, 'shadow.enabled': True, 'dim_unfocused.strength': .3},
    'usual profile': OWNER,
}
FRAMES = {'draw': 'all of ', 'blink': '8x16 pixels of ', 'move': 'the place of the pointer'}
ZOOMS = (2, 8)
EFFECT_SECONDS = 40
EFFECT_DRAWS = 20  # in a turn


class Scene(Session):
    """Windows on all monitors in turn, five to a subspace; the first subspace of each monitor is shown."""

    def __init__(self, outputs, windows, config=CONFIG, **env):
        places = [(i % outputs + 1, i // outputs // WINDOWS_PER_SUBSPACE + 1) for i in range(windows)]
        rules = ''.join(f'rule("w{i}", {{workspace = "o{output}d{subspace}", blur = true}})\n'
                        for i, (output, subspace) in enumerate(places))
        lines = ''.join(f'workspace("o{output}d{subspace}", {{"HEADLESS-{output}"}})\n'
                        for output, subspace in sorted(set(places)))
        super().__init__(config + lines + rules, WLR_HEADLESS_OUTPUTS=str(outputs), SHALE_CHECK_MODEL='0', **env)
        self.outputs, self.windows, self.places = outputs, windows, places

    def fill(self):
        self.drawer = self.client()
        for i in range(self.windows):
            self.drawer('open', f'w{i}')
        shown = sum(w['visible'] for w in self.state().listed())
        assert shown == sum(subspace == 1 for _, subspace in self.places), f'{shown} windows are shown'
        frames = None
        while frames != (frames := self.query('--perf')['frames']):  # until nothing draws
            time.sleep(.5)

    def draw(self, times, verb='draw', names=None):
        """New content in one window of each output, at the pace of the frame callbacks."""
        names = names or [f'w{i}' for i in range(self.outputs)]
        for _ in range(times):
            for name in names:
                self.drawer(verb, name)
            for name in names:
                self.wait(lambda name=name: self.drawer.take(f'frame {name}'), f'a frame of {name}')

    def cost(self):
        """CPU ms of the main thread and of all threads, and how often a thread woke up."""
        cpu, wakeups = {}, 0
        for task in Path(f'/proc/{self.server.pid}/task').iterdir():
            cpu[int(task.name)] = int((task/'schedstat').read_text().split()[0]) / 1e6
            status = (task/'status').read_text()
            wakeups += int(status.split('\nvoluntary_ctxt_switches:')[1].split()[0])
        return cpu[self.server.pid], sum(cpu.values()), wakeups


class EffectScene(Scene):
    """Five tiled windows and a floating one over them. The floating one draws; it has no focus, so it is dimmed."""

    def __init__(self, effects, mode, shim, recorded=False, private=False, zoom=1):
        config = ''.join(f'config("{key}", {json.dumps(value)})\n' for key, value in effects.items())
        config += 'config("xwayland.enabled", false)\nrule("top", {state = "floating", blur = true})\n'
        config += 'rule("w1", {private = "hide"})\n' if private else ''
        super().__init__(1, WINDOWS_PER_SUBSPACE, config, LD_PRELOAD=str(shim))
        self.passes = self.path/'gpu_time'
        self.passes.touch()
        self.env['GPU_TIME_FILE'] = str(self.passes)
        self.mode, self.recorded, self.zoom, self.steps = mode, recorded, zoom, 0
        self.passes_per_frame = 3 if private else 2 if zoom > 1 else 1  # what is behind it and a copy for the recorder; the larger picture

    def fill(self):
        self.ipc('monitor', 'HEADLESS-1', '--mode', self.mode)
        super().fill()
        self.drawer('open', 'top')
        self.ipc('node', next(w['id'] for w in self.state().listed() if w['app_id'] == 'w0'), '-f')
        if self.recorded:
            self.client()('watch', 'HEADLESS-1', '0', '0', '1', '1')
        if self.zoom > 1:
            self.ipc('config', 'zoom.max', str(self.zoom))
            self.ipc('monitor', 'HEADLESS-1', '--zoom', str(self.zoom))

    def move(self, times):
        """The pointer goes in a circle, one step in each frame. No frame callback tells of it."""
        for _ in range(times):
            self.steps += 1
            angle = self.steps / 40 * 2 * math.pi
            self.drawer('pointer', *(str(round(500 + 300 * turn(angle))) for turn in (math.cos, math.sin)), '1000', '1000')
            self.drawer('sync')
            time.sleep(2 / 144)

    def change(self, times, name, verb):
        if verb == 'move':
            self.move(times)
        else:
            self.draw(times, verb, [name])

    def count(self):
        """Shale's counters and the number of passes. A recorder can ask for one more frame between the two."""
        perf = self.query('--perf')
        while True:
            passes = len(self.passes.read_text().splitlines())
            before, perf = perf, self.query('--perf')
            if before['frames_rendered'] == perf['frames_rendered']:
                return perf, passes

    def turn(self, name, verb):
        """Of the median frame: GPU ms and pixels drawn. Of the mean frame: pixels damaged and main thread ms."""
        self.change(6, name, verb)  # the buffers of the monitor still have the damage of the turn before
        (perf, seen), cpu = self.count(), self.cost()[0]
        self.change(EFFECT_DRAWS, name, verb)
        cpu, (after, end) = self.cost()[0] - cpu, self.count()
        drawn = after['frames_rendered'] - perf['frames_rendered']
        passes = [tuple(map(int, line.split())) for line in self.passes.read_text().splitlines()[seen:end]]
        each = self.passes_per_frame
        assert len(passes) == drawn * each, f'{len(passes)} render passes in {drawn} frames, not {each} in each'
        gpu, pixels = (sum(statistics.median(p[i] for p in passes[k::each] if p[0] > 0) for k in range(each)) for i in (0, 1))
        return (gpu / 1e6, pixels,
                (after['damage_px'] - perf['damage_px']) / drawn, cpu / drawn)


def next_pid():
    """Each process and thread takes the next number, and this PID namespace has only the scene."""
    pid = os.fork()
    if pid == 0:
        os._exit(0)
    os.waitpid(pid, 0)
    return pid


def idle():
    with Scene(3, 30) as scene:
        scene.fill()
        frames, cost, pid = scene.query('--perf')['frames'], scene.cost(), next_pid()
        time.sleep(IDLE_SECONDS)
        started, after = next_pid() - pid - 1, scene.cost()
        frames = scene.query('--perf')['frames'] - frames
        scene.drawer.kill()
        return {'wakeups': after[2] - cost[2], 'cpu_ms': round(after[1] - cost[1], 2),
                'starts': started, 'frames': frames}


def frames(builds):
    """The fastest turn of a scene counts: other work on the machine only adds to one."""
    scenes = [Scene(outputs, windows) for outputs in (1, 3) for windows in (5, 30) for _ in builds]
    turns = {scene: [] for scene in scenes}
    with contextlib.ExitStack() as stack:
        for scene, build in zip(scenes, itertools.cycle(builds)):
            use(build)
            stack.enter_context(scene)
            scene.fill()
            stack.callback(scene.drawer.kill)
            scene.draw(20)
        for scene in scenes * TURNS:
            before, drawn = scene.cost(), scene.query('--perf')['frames_rendered']
            scene.draw(DRAWS)
            after = scene.cost()
            drawn = scene.query('--perf')['frames_rendered'] - drawn
            turns[scene].append([(after[i] - before[i]) / drawn for i in (0, 1)])
    print('| Build | Monitors | Windows | Main thread, ms per frame | All threads, ms per frame |\n|---|---|---|---|---|')
    for (scene, turn), build in zip(turns.items(), itertools.cycle(builds)):
        main_ms, all_ms = (min(column) for column in zip(*turn))
        print(f'| {build.name} | {scene.outputs} | {scene.windows} | {main_ms:.3f} | {all_ms:.2f} |')


def churn():
    """Memory and open files after 500 windows that opened and closed; the first 50 fill the caches."""
    with Scene(1, 0) as scene:
        client = scene.client()

        def held(windows):
            for _ in range(windows):
                client('open', 'w')
                client('close', 'w')
            memory = Path(f'/proc/{scene.server.pid}/smaps_rollup').read_text()
            return int(memory.split('\nPrivate_Dirty:')[1].split()[0]), len(os.listdir(f'/proc/{scene.server.pid}/fd'))
        before, after = held(50), held(500)
        client.kill()
        print(f'\n500 windows opened and closed: {before[0]} KiB of its own before, {after[0]} KiB after; '
              f'{before[1]} open files before, {after[1]} after')


def effects(build):
    """All scenes draw in turns, and the fastest turn counts. The small monitor shows whether the GPU time follows the area."""
    use(build)
    big, small, huge, shim = '2560x1440@144', '1280x720@144', '3840x2160@144', build/'test/libgpu_time.so'
    scenes = {(name, big): EffectScene(config, big, shim) for name, config in EFFECTS.items()}
    scenes['usual profile', small] = EffectScene(OWNER, small, shim)
    scenes['nothing, recorded', huge] = EffectScene(PLAIN, huge, shim, recorded=True)
    scenes['nothing, recorded, a window has private=hide', huge] = EffectScene(PLAIN, huge, shim, recorded=True, private=True)
    cells = {((*scene, 'top'), verb): [] for scene in scenes for verb in ('draw', 'blink')}
    cells |= {(('usual profile', big, 'w0'), verb): [] for verb in ('draw', 'blink')}
    scenes |= {(f'nothing, zoom {level}', big): EffectScene(PLAIN, big, shim, zoom=level) for level in ZOOMS}
    cells |= {((f'nothing, zoom {level}', big, 'top'), verb): [] for level in ZOOMS for verb in ('draw', 'move')}
    with contextlib.ExitStack() as stack:
        def start(scene):
            stack.enter_context(scene)
            scene.fill()
            stack.callback(lambda: [client.kill() for client in scene.clients])
        with ThreadPoolExecutor() as pool:
            list(pool.map(start, scenes.values()))
        end = time.monotonic() + EFFECT_SECONDS
        for ((name, mode, window), verb), turns in itertools.cycle(cells.items()):
            if len(turns) >= 2 and time.monotonic() > end:
                break
            turns.append(scenes[name, mode].turn(window, verb))
    print('| Effect | Monitor | Changed | GPU, ms per frame | Pixels damaged | Pixels drawn | Main thread, ms per frame |\n'
          '|---|---|---|---|---|---|---|')
    for ((name, mode, window), verb), turns in cells.items():
        gpu, pixels, damaged, cpu = (min(column) for column in zip(*turns))
        where = '' if verb == 'move' else 'a tile' if window == 'w0' else 'the floating window'
        print(f'| {name} | {mode.split("@")[0]} | {FRAMES[verb]}{where} | {gpu:.3f} | {damaged:.0f} | {pixels:.0f} | {cpu:.3f} |')
    print(f'\n{len(turns)} turns of {EFFECT_DRAWS} frames')


def use(build):
    os.environ |= {'SHALE_BIN': str(build/'src/shale'), 'WAYLAND_CLIENT_BIN': str(build/'test/wayland_test_client')}


def main():
    if sys.argv[1] == '--idle':
        print(json.dumps(idle()))
        return
    if sys.argv[1] == '--effects':
        effects(Path(sys.argv[2]).resolve())
        return
    builds = [Path(build).resolve() for build in sys.argv[1:]]
    rests = []
    for build in builds:  # beside the others: a scene at rest takes no CPU from them
        use(build)
        rests.append(subprocess.Popen(['unshare', '--user', '--map-current-user', '--pid', '--fork', '--mount-proc',
                                       sys.executable, __file__, '--idle'], stdout=subprocess.PIPE, text=True))
    frames(builds)
    for build, rest in zip(builds, rests):
        use(build)
        churn()
        out, _ = rest.communicate()
        assert rest.returncode == 0, 'the scene at rest failed'
        result = json.loads(out)
        print(f'{IDLE_SECONDS} s at rest, 3 monitors, 30 windows: {result["wakeups"]} wakeups, {result["cpu_ms"]} ms of CPU, '
              f'{result["starts"]} process starts, {result["frames"]} frames')


if __name__ == '__main__':
    main()
