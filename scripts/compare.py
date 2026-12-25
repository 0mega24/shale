#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""shale beside sway, and shale with effects beside swayfx: the same windows of the same client on a headless
monitor, in turns. `make compare` runs it; docs/performance.md explains the numbers. A report, not a gate.

compare.py [--gpu /dev/dri/renderD<N>] BUILD_DIR; without a GPU it takes the software renderer"""
import argparse
import contextlib
import itertools
import os
import signal
import socket
import statistics
import struct
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'test/support'))
import session  # noqa: E402
from bench import Scene  # noqa: E402
from session import Client, Session  # noqa: E402
from stream import Stream  # noqa: E402

MODES = ((2560, 1440), (3840, 2160))
COLUMNS = 5
WINDOWS = (5, 30)
BELOW = {5: 'w2', 30: 'w15'}  # a tile that the floating window covers in part
HIDDEN = ('w16', 'w17')  # wholly below it: they get no frame callback
TURNS = 6  # of each number; the fastest counts
FRAMES = 30  # in a turn
TRIES = 5  # until all windows draw in the same frames
IN_GROUPS = ', in groups'
SOFTWARE = {'TURNS': 2, 'FRAMES': 6, 'REST_SECONDS': 0, 'OPENINGS': 6}  # there the blur of swayfx takes 300 ms of CPU for a frame, and only the script is tested
PRESSES = 6  # in a turn; the median counts
OPENINGS = 50  # the same; one takes 12 to 31 ms, most of it the client, so the median of a few is a matter of luck
REST_SECONDS = 10  # an RTX 5060 takes about 5 to lower the clock of its memory from 14001 to 810 MHz
STARTS = 4
IDLE_SECONDS = 60
MONITOR = 'HEADLESS-1'
KEYS = {'Escape': 1, 'F1': 59, 'F2': 60, 'F3': 61, 'F4': 62}
# All that a program gets: the driver, and the folders and the headless backend of Session. Nothing names the session around it.
KEPT = ('PATH', 'LANG', 'LIBGL_DRIVERS_PATH', 'GBM_BACKENDS_PATH', '__EGL_VENDOR_LIBRARY_FILENAMES', 'LD_LIBRARY_PATH',
        'WLR_RENDER_DRM_DEVICE', 'WLR_RENDERER_FORCE_SOFTWARE', 'WLR_BACKENDS', 'WLR_RENDERER', 'WLR_LIBINPUT_NO_DEVICES',
        'XDG_RUNTIME_DIR', 'XDG_CONFIG_HOME', 'XDG_CACHE_HOME', 'XDG_DATA_HOME', 'XDG_STATE_HOME', 'SHALE_CHECK_MODEL')

SHALE = '''
config("xwayland.enabled", false)
config("overview.animation", "none")
config("border_width", 2)
config("outer_gap", 0)
config("focused_border_color", "#4C7899")
config("unfocused_border_color", "#333333")
monitor("unknown:unknown:{monitor}", {{mode = "{width}x{height}@{rate}"}})
workspace("1", {{"{monitor}"}})
workspace("2", {{"{monitor}"}})
rule("top", {{state = "floating", size = "50%x50%", position = "50%,50%"}})
bind("F1", function() shale.run("node", "-f", "east") end)
bind("F2", function() shale.run("node", "-f", "west") end)
bind("F3", function() shale.run("overview", "toggle") end)
bind("F4", "shalec node -f east")
'''
SHALE_EFFECTS = '''
config("opacity.default", 0.9)
config("corner.radius", 12)
config("shadow.enabled", true)
config("shadow.blur_sigma", 20)
config("shadow.color", "#0000007F")
config("blur.enabled", true)
config("blur.passes", 3)
config("blur.radius", 5)
config("blur.noise", 0.02)
config("blur.brightness", 0.9)
config("blur.contrast", 0.9)
config("blur.saturation", 1.1)
rule("*", {blur = true})
'''
SWAY = '''
xwayland disable
output {monitor} mode --custom {width}x{height}@{rate}Hz
workspace 1
client.focused #4C7899 #4C7899 #FFFFFF #4C7899 #4C7899
client.focused_inactive #333333 #333333 #FFFFFF #333333 #333333
client.unfocused #333333 #333333 #FFFFFF #333333 #333333
for_window [app_id=".*"] border pixel 2
for_window [app_id="^top$"] floating enable, resize set {half_width} {half_height}, move absolute position {left} {top}
bindsym F1 focus right
bindsym F2 focus left
'''
SWAYFX = '''
animation_duration_ms 0
corner_radius 12
shadows enable
shadows_on_csd enable
shadow_blur_radius 20
shadow_color #0000007F
blur enable
blur_xray disable
blur_passes 3
blur_radius 5
blur_noise 0.02
blur_brightness 0.9
blur_contrast 0.9
blur_saturation 1.1
for_window [app_id=".*"] opacity 0.9
'''


class Watcher(Client):
    """Says when the color of one pixel of the monitor changes. Each new picture is copied for it, as for a recorder."""

    def __init__(self, desk, x, y):
        self.changed_at = 0
        super().__init__(desk, 'WAYLAND_CLIENT_BIN')
        desk.clients.append(self)
        self('watch', MONITOR, str(x), str(y), '1', '1')
        self.change('the first picture')

    def read(self):
        super().read()
        if any(event.startswith('watch ') for event in self.events):
            self.changed_at = time.perf_counter()

    def kill(self):
        self.session.clients.remove(self)
        super().kill()

    def change(self, what):
        """The time of the next other color."""
        self.session.wait(lambda: self.changed_at, what)
        self.events = [event for event in self.events if not event.startswith('watch ')]
        at, self.changed_at = self.changed_at, 0
        return at


class Desk(Session):
    """One compositor. Session starts shale and talks to it; here a socket that answers is enough of a start."""
    cost = Scene.cost

    def __init__(self, name, program, effects, size, shim, rate=144):
        super().__init__(SHALE_CHECK_MODEL='0')
        width, height = self.size = size
        self.name, self.is_shale = name, program.name == 'shale'
        self.env = {key: value for key, value in self.env.items() if key in KEPT}
        self.passes = self.path/'gpu_time'
        self.env |= {'HOME': str(self.path), 'SWAYSOCK': str(self.path/'sway'), 'GPU_TIME_FILE': str(self.passes)}
        words = {'monitor': MONITOR, 'width': width, 'height': height, 'rate': rate,
                 'half_width': width // 2, 'half_height': height // 2, 'left': width // 4, 'top': height // 4}
        self.swaymsg = program.parent/'swaymsg'
        if self.is_shale:
            with (self.path/'config/shale/init.lua').open('a') as config:
                config.write(SHALE.format(**words) + (SHALE_EFFECTS if effects else ''))
            self.start = [program]
            self.env['PATH'] = f"{program.parents[1]/'shalec'}:{self.env['PATH']}"  # as after an install
        else:
            (self.path/'sway.conf').write_text(SWAY.format(**words) + (SWAYFX if effects else ''))
            self.start = [program, '--unsupported-gpu', '--config', self.path/'sway.conf']
        self.shim = str(shim)
        self.in_groups = set()  # so many windows never draw in the same frames

    def __enter__(self):
        started = time.perf_counter()
        with self.log.open('w') as log:
            self.server = subprocess.Popen(self.start, env=self.env | {'LD_PRELOAD': self.shim}, stdin=subprocess.DEVNULL,
                                           stdout=log, stderr=subprocess.STDOUT)
        try:
            with socket.socket(socket.AF_UNIX) as wayland:
                while True:
                    assert self.server.poll() is None and time.perf_counter() < started + 30, f'{self.name} does not start'
                    name = next((path for path in self.path.glob('wayland-*') if path.suffix != '.lock'), None)
                    with contextlib.suppress(FileNotFoundError, ConnectionRefusedError):
                        if name:
                            wayland.connect(str(name))
                            break
                    time.sleep(.0005)
                self.socket_ms = (time.perf_counter() - started) * 1000
                wayland.settimeout(30)
                wayland.sendall(struct.pack('=III', 1, 12 << 16, 2))  # wl_display.sync
                assert wayland.recv(64), f'{self.name} closed the connection'
                self.answer_ms = (time.perf_counter() - started) * 1000
            self.env['WAYLAND_DISPLAY'] = name.name
            card = self.env.get('WLR_RENDER_DRM_DEVICE')
            opened = {os.path.realpath(fd) for fd in Path(f'/proc/{self.server.pid}/fd').iterdir()}
            assert card is None or card in opened, f'{self.name} does not draw on {card}'
        except BaseException:
            self.__exit__(*sys.exc_info())
            raise
        return self

    def __exit__(self, kind, value, traceback):
        for process in [client.process for client in self.clients]:
            process.kill()
            process.wait()
        ended = self.server.poll()
        if ended is None:
            self.server.send_signal(signal.SIGTERM)
            try:
                self.server.wait(10)
            except subprocess.TimeoutExpired:
                self.server.kill()
                self.server.wait()
        if kind is not None:
            print(f'--- the end of the log of {self.name}, status {ended}\n{self.tail()}', file=sys.stderr)
        self.selector.close()
        self.directory.cleanup()

    def wait(self, condition, what):
        def checked():
            assert all(client.process.poll() is None for client in self.clients), f'{self.name}: a client ended, no {what}'
            return condition()
        return super().wait(checked, f'{what} ({self.name})')

    # --- the few commands that differ
    def do(self, shale, sway):
        if self.is_shale:
            self.ipc(*shale)
        else:
            subprocess.run([self.swaymsg, sway], env=self.env, check=True, stdout=subprocess.DEVNULL)

    def boxes(self):
        stream = Stream(self)
        stream.apply()
        stream.close()
        return {window['app_id']: window for window in stream.windows.values()}

    def focus(self, window):
        self.do(['node', self.boxes()[window]['id'], '-f'] if self.is_shale else (), f'[app_id="^{window}$"] focus')

    def show(self, workspace):
        self.do(['subspace', workspace, '-f'], f'workspace {workspace}')

    def rate(self, rate):
        mode = f'{self.size[0]}x{self.size[1]}@{rate}'
        self.do(['monitor', MONITOR, '--mode', mode], f'output {MONITOR} mode --custom {mode}Hz')
        self.settle()

    # --- the scene
    def settle(self):
        """Until it does nothing."""
        before = None
        while before is None or self.cost()[1] - before > .5:
            before = self.cost()[1]
            time.sleep(.1)

    def fill(self, count):
        """COLUMNS columns of tiles, all of one size, and a floating window over the middle."""
        self.drawer = self.client()
        self.drawer('layer', 'wall', 'background', '0', 'wall')
        self.settle()
        self.empty_mib = self.memory()
        self.drawer('open', 'w0')
        self.do(['node', '--split', 'east', COLUMNS], 'splith')
        for i in range(1, COLUMNS):
            self.drawer('open', f'w{i}')
        rows = count // COLUMNS
        for column in range(COLUMNS if rows > 1 else 0):
            self.focus(f'w{column}')
            self.do(['node', '--split', 'south', rows], 'splitv')
            for i in range(rows - 1):
                self.drawer('open', f'w{COLUMNS + column * (rows - 1) + i}')
        self.drawer('open', 'top')
        self.below = BELOW[count]
        self.names = [*(name for i in range(count) if (name := f'w{i}') not in HIDDEN), 'top']
        self.focus('w0')
        self.settle()
        self.full_mib = self.memory()

    def memory(self):
        rollup = Path(f'/proc/{self.server.pid}/smaps_rollup').read_text()
        return int(rollup.split('\nPss:')[1].split()[0]) / 1024

    # --- a turn of each kind; each returns its numbers
    def play(self, names, verb=(), rate=144, count=None):
        for name in names:
            self.drawer('play', name, str(count or FRAMES), str(rate), *verb)
        missed = 0
        for name in names:
            line = self.wait(lambda name=name: next((e for e in self.drawer.events if e.startswith(f'played {name} ')), None),
                             f'the frames of {name}')
            self.drawer.events.remove(line)
            missed = max(missed, int(line.split()[2]))
        return missed

    def frames(self, names, verb=(), rate=144):
        """CPU ms of the main thread and of all threads for each frame, and the frames missed of a hundred."""
        before = self.cost()
        missed = self.play(names, verb, rate)
        after = self.cost()
        return (after[0] - before[0]) / FRAMES, (after[1] - before[1]) / FRAMES, 100 * missed / (FRAMES + missed)

    def gpu(self, names, verb=()):
        """GPU ms and thousand pixels for each frame, by the end of the name of their row. The line of a pass comes with the next
        one, so that of a first play is left out. With fewer passes than contents the frames of these windows were not real, here
        and in frames(). The windows can also fall into groups that draw in turns: the same pixels in more passes, and small ones
        cost less for each pixel. Such a turn is played again, and where it is never different it has rows of its own."""
        self.passes.touch()
        self.play(names, verb, count=4)
        for _ in range(1 if len(names) in self.in_groups else TRIES):
            seen = len(self.passes.read_text().splitlines())
            self.play(names, verb)
            passes = [tuple(map(int, line.split())) for line in self.passes.read_text().splitlines()[seen:]]
            assert len(passes) >= FRAMES * .9, f'{self.name}: {len(passes)} render passes in {FRAMES} frames'
            gpu, pixels = (sum(column) / FRAMES for column in zip(*passes))
            assert pixels >= 8 * 16, f'{self.name}: {pixels} pixels drawn in a frame'
            if statistics.median(drawn for _, drawn in passes) >= .9 * pixels:
                return {': GPU, ms per frame': gpu / 1e6, ': pixels drawn, thousand per frame': pixels / 1000}
        self.in_groups.add(len(names))
        return {f'{IN_GROUPS}: GPU, ms per frame': gpu / 1e6, f'{IN_GROUPS}: pixels drawn, thousand per frame': pixels / 1000,
                f'{IN_GROUPS}: render passes per frame': len(passes) / FRAMES}

    def presses(self, x, y, there, back):
        """ms from a key to another color of a pixel."""
        self.drawer('modifiers', '0')  # brings the keyboard. No pointer: Mesa's software renderer crashes on the cursor of sway
        watcher = Watcher(self, x, y)
        times = []
        for name in (there, back) * PRESSES:
            time.sleep(.03)
            pressed = time.perf_counter()
            self.drawer('key', str(KEYS[name]), '1')
            changed = watcher.change(f'the picture after {name}')
            if name == there:
                times.append((changed - pressed) * 1000)
            self.drawer('key', str(KEYS[name]), '0')
        watcher.kill()
        return statistics.median(times),

    def answers(self):
        """What a person feels, while the card has work: every window draws before each number."""
        for work in [lambda: self.presses(0, 100, 'F1', 'F2'), self.openings, lambda: self.presses(0, 100, 'F4', 'F2'),
                     lambda: self.presses(0, 100, 'F3', 'Escape')][:4 if self.is_shale else 2]:
            self.play(self.names)
            yield from work()

    def openings(self):
        """ms from the request of a client to the first picture with its window, alone on a workspace."""
        self.show('2')
        watcher = Watcher(self, self.size[0] // 2, self.size[1] // 2)
        times = []
        for _ in range(OPENINGS):
            time.sleep(.03)
            asked = time.perf_counter()
            self.drawer('open', 'new')
            times.append((watcher.change('the picture of a new window') - asked) * 1000)
            self.drawer('close', 'new')
            watcher.change('the picture without it')
        watcher.kill()
        self.show('1')
        self.settle()
        return statistics.median(times),


PLAYS = {  # the windows that draw, and how
    'the floating window': lambda desk: (['top'], ()),
    '8x16 pixels of it': lambda desk: (['top'], ('blink',)),
    'a tile below it': lambda desk: ([desk.below], ()),
    'every window': lambda desk: (desk.names, ()),
}


def number(turns):
    """The fastest turn, and how far apart the fastest of the even and of the odd turns are, in percent of it. None: one turn."""
    best = min(turns)
    if len(turns) < 2:
        return best, None
    worse = max(min(turns[::2]), min(turns[1::2]))
    return best, 0 if worse == best else 100 * (worse - best) / best if best else 100


class Report:
    def __init__(self):
        self.slower, self.spreads = [], []

    def table(self, title, rows, names):
        """rows: a text to the turns of each compositor, in the order of names."""
        print(f'\n### {title}\n\n| | {" | ".join(names)} |\n|---|{"---|" * len(names)}')
        for text, columns in rows.items():
            cells = {name: number(turns) for name, turns in zip(names, columns) if turns}
            print(f'| {text} | {" | ".join(self.cell(cells.get(name)) for name in names)} |', flush=True)
            self.spreads += [spread for best, spread in cells.values() if spread is not None and best >= .05]
            for ours, theirs in (names[:2], names[2:]) if IN_GROUPS not in text else ():  # their groups can differ
                if ours in cells and theirs in cells:
                    (a, spread), (b, other) = cells[ours], cells[theirs]
                    if a - b > max(spread or 0, other or 0, 3) / 100 * b and a - b > .005:
                        self.slower.append(f'- {title}, {text}: {ours} {a:.3g}, {theirs} {b:.3g}' + (f' ({a / b:.2f} times)' if b else ''))

    @staticmethod
    def cell(value):
        if value is None:
            return '-'
        best, spread = value
        return (f'{best:.3f}' if best < 10 else f'{best:.1f}') + ('' if spread is None else f' ±{spread:.0f}%')

    def end(self):
        if not self.spreads:
            return
        print(f'\nTwo halves of one run differ by {statistics.median(self.spreads):.0f}% in the median and by '
              f'{max(self.spreads):.0f}% at most (numbers from 0.05 on).')
        print('\nWhere shale costs more than its twin, by more than the two halves differ and by 3% or more:\n' +
              ('\n'.join(self.slower) or '- nowhere'))


def is_nvidia(gpu):
    return (Path('/sys/class/drm')/gpu.name/'device/vendor').read_text().strip() == '0x10de'


def alone(gpu):
    """Another program that computes on the card changes every number."""
    if gpu is None or not is_nvidia(gpu):
        return
    card = (Path('/sys/class/drm')/gpu.name/'device').resolve()
    others = subprocess.run(['nvidia-smi', '-i', card.name, '--query-compute-apps=pid,process_name', '--format=csv,noheader'],
                            check=True, capture_output=True, text=True).stdout.strip()
    if others:
        sys.exit(f'stopped: another program computes on {gpu}:\n{others}')


def starts(kinds, shim, report):
    """ms until there is a socket and until it answers, and until shale has read its config and left again."""
    times = {name: [] for name, _, _ in kinds}
    lua = []
    for _ in range(STARTS):
        for name, program, effects in kinds:
            with Desk(name, program, effects, MODES[0], shim) as desk:
                times[name].append((desk.socket_ms, desk.answer_ms))
        for config in ('/dev/null', ROOT/'contrib/reference-config.lua'):
            begin = time.perf_counter()
            subprocess.run([kinds[0][1], '--check-config', config], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            lua.append((time.perf_counter() - begin) * 1000)
    rows = {text: [[turn[i] for turn in turns] for turns in times.values()]
            for i, text in enumerate(('to the socket, ms', 'to its first answer, ms'))}
    report.table('Start', rows, [*times])
    empty, full = min(lua[::2]), min(lua[1::2])
    print(f'\nLua: shale --check-config takes {full:.1f} ms with contrib/reference-config.lua and {empty:.1f} ms with an empty file '
          f'(wanted: at most 50 ms)')


def group(kinds, shim, size, count, report, idle):
    """The four beside each other with one scene, in turns."""
    names = [name for name, _, _ in kinds]
    desks = [Desk(*kind, size, shim) for kind in kinds]
    rows = {}

    def turns(text, work, number=None):
        """work gives one or more numbers; text has a name for each, or a start for the names that work gives."""
        for _ in range(number or TURNS):
            for desk in desks:
                values = work(desk)
                named = {text + end: value for end, value in values.items()} if isinstance(values, dict) else dict(zip(text, values))
                for name, value in named.items():
                    rows.setdefault(name, [[] for _ in desks])[desks.index(desk)].append(value)

    try:
        with contextlib.ExitStack() as stack:
            def start(desk):
                stack.enter_context(desk)
                desk.fill(count)
            with ThreadPoolExecutor() as pool:
                list(pool.map(start, desks))
            if idle:
                before = [desk.cost() for desk in desks]
                time.sleep(IDLE_SECONDS)
                for text, i in ('wakeups in an idle minute', 2), ('CPU in an idle minute, ms', 1):
                    rows[text] = [[desk.cost()[i] - cost[i]] for desk, cost in zip(desks, before)]
            rows['memory without a window, MiB'] = [[desk.empty_mib] for desk in desks]
            rows[f'memory with {count} tiles and a floating window, MiB'] = [[desk.full_mib] for desk in desks]
            for text, play in PLAYS.items():
                turns([f'{text}: main thread, ms per frame', f'{text}: all threads, ms per frame', f'{text}: missed at 144 Hz, %'],
                      lambda desk, play=play: desk.frames(*play(desk)))
            for text, play in PLAYS.items():
                turns(text, lambda desk, play=play: desk.gpu(*play(desk)), min(TURNS, 4))
            if size == MODES[0]:
                turns(['key to focus, ms', 'open a window, ms', 'key to focus through `shalec`, ms',
                       'key to the Overview, ms (wanted: at most 100)'], Desk.answers, 2)
                time.sleep(REST_SECONDS)
                turns(['key to focus, the card at rest, ms'], lambda desk: desk.presses(0, 100, 'F1', 'F2'), 2)
            for desk in desks:
                desk.rate(60)
            turns([None, None, 'every window: missed at 60 Hz, %'], lambda desk: desk.frames(desk.names, rate=60), 2)
    finally:  # also what is there when a later part fails
        rows.pop(None, None)
        report.table(f'{size[0]}x{size[1]}, {count} tiles', rows, names)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--gpu', type=Path)
    parser.add_argument('build', type=lambda path: Path(path).resolve())
    args = parser.parse_args()
    alone(args.gpu)
    built = subprocess.run(['nix', 'build', '--inputs-from', ROOT, '--no-link', '--print-out-paths', 'nixpkgs#sway-unwrapped',
                            'nixpkgs#swayfx-unwrapped'], check=True, stdout=subprocess.PIPE, text=True).stdout.split()
    sway, swayfx = (next(Path(path)/'bin/sway' for path in built if f'-{name}-unwrapped-' in path) for name in ('sway', 'swayfx'))
    os.environ['WAYLAND_CLIENT_BIN'] = str(args.build/'test/wayland_test_client')
    if args.gpu:
        os.environ |= {'WLR_RENDER_DRM_DEVICE': str(args.gpu), 'WLR_RENDERER_FORCE_SOFTWARE': '0'}
        if is_nvidia(args.gpu):  # the Nix shell knows only Mesa
            driver = Path('/run/opengl-driver')
            os.environ |= {'LD_LIBRARY_PATH': str(driver/'lib'), 'GBM_BACKENDS_PATH': str(driver/'lib/gbm'),
                           '__EGL_VENDOR_LIBRARY_FILENAMES': str(driver/'share/glvnd/egl_vendor.d/10_nvidia.json')}
            assert Path(os.environ['__EGL_VENDOR_LIBRARY_FILENAMES']).exists(), 'no driver of NVIDIA in /run/opengl-driver'
    else:
        os.environ['WLR_RENDERER_FORCE_SOFTWARE'] = '1'
        session.HANG = 120
        globals().update(SOFTWARE)
    shale, shim = args.build/'src/shale', args.build/'test/libgpu_time.so'
    kinds = [('shale', shale, False), ('sway', sway, False), ('shale with effects', shale, True), ('swayfx', swayfx, True)]
    print('\n'.join(subprocess.check_output([program, '--version'], text=True).strip() for program in (shale, sway, swayfx)))
    print(f'{args.gpu or "software renderer"}, load {os.getloadavg()[0]:.1f}')
    begin, report = time.monotonic(), Report()
    try:
        starts(kinds, shim, report)
        for size, count in itertools.product(MODES, WINDOWS):
            alone(args.gpu)
            group(kinds, shim, size, count, report, idle=(size, count) == (MODES[0], WINDOWS[-1]))
        alone(args.gpu)
    finally:
        report.end()
    print(f'\n{time.monotonic() - begin:.0f} s, {IDLE_SECONDS} of them idle')


if __name__ == '__main__':
    main()
