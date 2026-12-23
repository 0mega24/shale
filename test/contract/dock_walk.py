#!/usr/bin/env python3
"""A walk over dock, undock, lid and reload steps with three outputs (shale-h5c). Each workspace has a subspace on
each output, and the lines say where it goes while that is away.
After each step every window is there, a window is home when its output is on, a visible one is on its
monitor, the rings are right, super+N shows workspace N on every output, and the focus is valid. Windows
that share a workspace also swap, rotate, float, go fullscreen, move and get a preselection and a new neighbour.
In one walk any monitor will do while the own one is away."""
import json
import os
from pathlib import Path
import random
import shutil
import signal
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import headless_env, start_shale, wait_until, write_config  # noqa: E402

NAMES = ('laptop', 'primary', 'secondary')
WALKS, STEPS = ((3, True), (4, True), (5, True), (8, True), (35, True), (8, False)), 30  # seed, and as at a dock
HOME = {'L3': (1, '3'), 'P3': (2, '3'), 'P4': (2, '4'), 'S4': (3, '4'), 'F2': (3, '2'),
        'FP': (2, '2')}


def config(count, mark, dock):
    """dock: the laptop keeps its own subspaces, and takes the others. The external ones take each other's."""
    lists = (('{"laptop"}', '{"primary", "laptop"}', '{"secondary", "primary", "laptop"}') if dock else
             ('{"laptop", "any"}', '{"primary", "any"}', '{"secondary", "any"}'))
    return f'''
config("scratchpad.default", "{mark}")
config("window_gap", 0)
profile("default", {{show = {{duration_ms = 0}}, hide = {{duration_ms = 0}}, geometry = {{duration_ms = 0}}}})
for i, name in ipairs({{"laptop", "primary", "secondary"}}) do
    monitor("unknown:unknown:HEADLESS-" .. i, {{name = name, pos = {{({{1280, 3200, 7040}})[i], 0}}}})
end
for i = 1, {count} do workspace(tostring(i), {', '.join(lists)}) end
'''


class Walk:
    def __init__(self, runtime, seed, dock):
        self.env = headless_env(runtime, WLR_HEADLESS_OUTPUTS='1')
        self.random, self.steps, self.mark, self.count = random.Random(seed), [], 0, 4
        self.dock = dock
        write_config(self.env, config(self.count, 'start', dock))
        self.server = start_shale(self.env, Path(runtime, 'shale.log'))
        self.exist, self.on = [1], {1}  # outputs of the backend, oldest first; the enabled ones
        self.parked = False  # the laptop is off and no output has taken its windows
        self.clients, self.home = [], dict(HOME)

    def ipc(self, *args):
        return subprocess.check_output([self.env['SHALEC_BIN'], *args], env=self.env, text=True)

    def query(self, what):
        return json.loads(self.ipc('query', what, '--json'))

    def live(self):
        return {int(m['connector'][-1]): m for m in self.query('-M') if m['enabled']}

    def outputs(self, now):
        wait_until(lambda: set(self.live()) == now, 5, f'outputs {now}')
        if 1 not in self.on and 1 in now:
            self.parked = False
        elif 1 in self.on and 1 not in now:
            self.parked = True
        self.on = now

    def plug(self):
        n = min({1, 2, 3} - set(self.exist))
        self.server.send_signal(signal.SIGUSR2)
        self.exist.append(n)
        self.outputs(self.on | {n})

    def unplug(self):
        self.server.send_signal(signal.SIGHUP)
        self.outputs(self.on - {self.exist.pop()})

    def switch(self, n, to):
        self.ipc('monitor', f'HEADLESS-{n}', '--enabled', str(to).lower())
        self.outputs(self.on | {n} if to else self.on - {n})

    def reload(self):
        self.count = 9 - self.count
        self.mark += 1
        write_config(self.env, config(self.count, f'm{self.mark}', self.dock))
        self.server.send_signal(signal.SIGUSR1)
        wait_until(lambda: self.ipc('config', 'scratchpad.default').strip() == f'm{self.mark}', 5, 'the reload')

    def shared(self, state='tiled'):
        """Windows in this state on the focused subspace, when it is on a monitor."""
        windows = [w for w in self.query('--windows') if w['visible'] and w['state'] == state]
        return [w for w in windows if self.on and w['monitor']['name'] == self.focused()]

    def focused(self):
        return self.ipc('query', '-M', '-m', 'focused').strip()

    def swap(self):
        if len(windows := self.shared()) > 1:
            a, b = self.random.sample(windows, 2)
            self.steps[-1] += f' {a["app_id"]} {b["app_id"]}'
            a_home, b_home = self.home[a['app_id']], self.home[b['app_id']]
            self.home[a['app_id']], self.home[b['app_id']] = b_home, a_home
            self.ipc('node', a['id'], '-s', b['id'])

    def rotate(self):
        self.ipc('node', '-C', self.random.choice(('forward', 'backward')))

    def toggle(self):
        """A window that leaves the tree and returns at once is where it was."""
        state, to = self.random.choice((('tiled', 'floating'), ('floating', 'tiled'), ('tiled', 'fullscreen'),
                                        ('fullscreen', 'tiled')))
        if windows := self.shared(state):
            w = self.random.choice(windows)
            self.steps[-1] += f' {w["app_id"]} {to}'
            if state == 'tiled':
                self.ipc('node', w['id'], '-p', '~west')  # it ends when the window leaves the tree
                before = {w['app_id']: w['rectangle'] for w in self.shared()}
                self.ipc('node', w['id'], '-t', to)
                self.ipc('node', w['id'], '-t', 'tiled')
                after = {w['app_id']: w['rectangle'] for w in self.shared()}
                assert after == before, f'{w["app_id"]} {to} and back: {after}, was {before}'
            self.ipc('node', w['id'], '-t', to)

    def send(self):
        """The subspace it goes to is its home from now on."""
        there = [w for w in self.query('--windows') if self.on and w['monitor']['name'] == self.focused() and
                 not w['visible'] and w['state'] == 'tiled']
        if there and (here := self.shared()):
            w, to = self.random.choice(here), self.random.choice(there)
            self.steps[-1] += f' {w["app_id"]} {to["app_id"]}'
            self.home[w['app_id']] = self.home[to['app_id']]
            self.ipc('node', w['id'], '-n', to['id'])

    def preselect(self):
        if windows := self.shared():
            w = self.random.choice(windows)
            self.steps[-1] += f' {w["app_id"]}'
            self.ipc('node', w['id'], '-p', self.random.choice(('west', 'east', 'north', 'south')))

    def new(self):
        """Its home is the subspace it opens on."""
        app = f'N{len(self.home)}'
        if self.on and len(self.home) < 9:
            n = next(n for n, m in self.live().items() if m['name'] == self.focused())
            self.home[app] = (n, self.shown)
            self.open(app)
            at = {w['app_id']: w['subspace']['id'] for w in self.query('--windows')}
            for other in at:  # the subspace of another monitor can be here too
                if other != app and at[other] == at[app]:
                    self.home[app] = self.home[other]

    def open(self, app):
        self.clients.append(subprocess.Popen([self.env['HEADLESS_CLIENT_BIN']], stdout=subprocess.DEVNULL,
                                             env=self.env | {'SHALE_HEADLESS_APP_ID': app}))
        wait_until(lambda: app in [w['app_id'] for w in self.query('--windows') if w['focused'] or
                                       self.shared('fullscreen')], 5, app)

    def step(self):
        moves = [('reload', self.reload)]
        moves += [(f'on {n}', lambda n=n: self.switch(n, True)) for n in self.exist if n not in self.on]
        if len(self.on) > 1:
            moves += [(f'off {n}', lambda n=n: self.switch(n, False)) for n in self.on]
        if len(self.exist) < 3:
            moves += [('plug', self.plug)] * 2
        if self.exist:
            moves += [('unplug', self.unplug)] * 2
        if self.dock:
            moves += [('swap', self.swap), ('rotate', self.rotate), ('float', self.toggle), ('new', self.new),
                      ('send', self.send),
                      ('preselect', self.preselect)]
        name, move = self.random.choice(moves)
        self.steps.append(name)
        move()
        self.check()

    def check(self):
        live, want = self.live(), [str(n + 1) for n in range(self.count)]
        for n, monitor in live.items():
            ring = self.ipc('query', '--subspaces', '-m', monitor['name']).split()
            own = ring if len(self.on) == 3 else ring[:len(want)]
            assert own == want, f'ring of {NAMES[n - 1]}: {ring}'
        self.check_windows(None)
        if live:
            number = self.random.choice(sorted({subspace for _, subspace in HOME.values()}))
            if self.dock:
                self.steps.append(f'super+{number}')
                self.ipc('workspace', '-a', number)
                self.shown = number
                self.check_windows(number)

    def check_windows(self, shown):
        windows, live = {w['app_id']: w for w in self.query('--windows')}, self.live()
        assert windows.keys() == self.home.keys(), f'windows {sorted(windows)}'
        names = [m['name'] for m in live.values()]
        for app, (n, subspace) in self.home.items():
            w = windows[app]
            where = f'{app} is on {w["monitor"]["name"]}/{w["subspace"]["name"]}, visible {w["visible"]}'
            if n in live:
                assert (w['monitor']['name'], w['subspace']['name']) == (live[n]['name'], subspace), where
            if (w['visible'] or w['state'] == 'tiled') and w['monitor']['name'] in names:
                x, y, width, height = (w['rectangle'][k] for k in ('x', 'y', 'width', 'height'))
                monitor = next(m['rectangle'] for m in live.values() if m['name'] == w['monitor']['name'])
                assert monitor['x'] <= x + width / 2 < monitor['x'] + monitor['width'] and \
                    monitor['y'] <= y + height / 2 < monitor['y'] + monitor['height'], \
                    f'{where}, at {x},{y}, its monitor starts at {monitor["x"]},{monitor["y"]}'
            # A laptop that parks hides its windows, also the ones that merged into it.
            hidden = self.parked and w['monitor']['name'] not in names
            if shown is not None and not hidden:
                assert w['visible'] == (subspace == shown), f'{where}, want subspace {shown}'
        focused = [w for w in windows.values() if w['focused']]
        assert len(focused) <= 1 and all(w['visible'] for w in focused), f'focus {focused}'
        if live:
            name = self.ipc('query', '-M', '-m', 'focused').strip()
            assert name in names, f'focused monitor {name}'
            on_screen = [w for w in windows.values() if w['visible'] and w['monitor']['name'] == name]
            assert bool(focused) == bool(on_screen), f'focus {focused}, on screen {on_screen}'

    def finish(self):
        """A reload while an output is away. Then every output is back, and every window at home."""
        if len(self.on) == 3 or not self.on:
            (self.unplug if self.on else self.plug)()
        for w in self.query('--windows'):
            if w['state'] == 'fullscreen':
                self.ipc('node', w['id'], '-t', 'tiled')
            if w['state'] == 'tiled':
                self.ipc('node', w['id'], '-p', '~west')
        self.reload()
        self.check_windows(None)
        self.check_full()
        for n in self.exist:
            if n not in self.on:
                self.switch(n, True)
        while len(self.exist) < 3:
            self.plug()
        self.check_windows(None)
        self.check_full()

    def check_full(self):
        """The tiled windows of each monitor fill it."""
        for m in self.live().values():
            tiled = [w['rectangle'] for w in self.query('--windows') if w['visible'] and w['state'] == 'tiled' and
                     w['monitor']['name'] == m['name']]
            area = sum(r['width'] * r['height'] for r in tiled)
            assert not tiled or area == m['rectangle']['width'] * m['rectangle']['height'], \
                f'{m["name"]} is not full: {tiled}'

    def run(self):
        self.plug()
        self.plug()
        for app, (n, subspace) in HOME.items():
            self.ipc('subspace', '-f', f'{self.live()[n]["name"]}/{subspace}')
            self.open(app)
            if app.startswith('F'):
                self.ipc('node', '-t', 'floating')
        for x in (7100, 7040):  # a floating window keeps its place on an output that moves, a hidden tile too
            before = self.offset('F2', 3)
            self.ipc('monitor', 'HEADLESS-3', '--pos', f'{x},0')
            assert self.live()[3]['rectangle']['x'] == x and self.offset('F2', 3) == before, \
                f'F2 was at {before} of its output, is at {self.offset("F2", 3)}'
            assert self.offset('S4', 3) == 0, f'S4, on a hidden workspace, is at {self.offset("S4", 3)} of its output'
        before = self.offset('F2', 3)  # and on one that goes and comes back (shale-fhom)
        self.unplug()
        self.plug()
        assert self.offset('F2', 3) == before, f'F2 was at {before} of its output, is at {self.offset("F2", 3)}'
        if self.dock:  # a fullscreen window that merges covers the focused one, so it gets the focus
            ids = {w['app_id']: w['id'] for w in self.query('--windows')}
            self.ipc('node', ids['F2'], '-t', 'fullscreen')
            self.ipc('node', ids['FP'], '-f')
            self.unplug()
            assert [w['app_id'] for w in self.query('--windows') if w['focused']] == ['F2'], 'F2 has no focus'
            self.ipc('node', '-t', 'floating')
            self.plug()
        self.check()
        for _ in range(STEPS):
            self.step()
        if self.dock:
            self.finish()

    def offset(self, app, n):
        w = next(w for w in self.query('--windows') if w['app_id'] == app)
        return w['rectangle']['x'] - self.live()[n]['rectangle']['x']

    def close(self):
        for process in [*self.clients, self.server]:
            process.terminate()
            process.wait(10)


def walk(seed, dock=True):
    with tempfile.TemporaryDirectory(prefix='shale-walk-') as runtime:
        w = Walk(runtime, seed, dock)
        try:
            w.run()
        except (AssertionError, subprocess.CalledProcessError) as error:
            died = '' if w.server.poll() is None else f' (shale exited {w.server.returncode})'
            return f'seed {seed}, dock {dock}: {", ".join(w.steps)}: {error}{died}'
        finally:
            w.close()
            if keep := os.environ.get('WALK_LOG'):  # for a developer: the log of shale stays
                shutil.copy(Path(runtime, 'shale.log'), keep)


walks = [(int(a), r) for a in sys.argv[1:] for r in (True, False)] or WALKS
failures = [f for f in (walk(*w) for w in walks) if f]
assert not failures, '\n'.join(failures)
print('dock walk OK')
