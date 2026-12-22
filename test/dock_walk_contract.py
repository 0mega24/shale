#!/usr/bin/env python3
"""A walk over dock, undock, lid and reload steps with roles, groups and three outputs (shale-h5c).
After each step every window is there, a window is home when its output is on, the rings are right,
super+N shows desktop N of every output, and the focus is valid."""
import json
from pathlib import Path
import random
import signal
import subprocess
import sys
import tempfile
from desktop_session import headless_env, start_shale, wait_until, write_config

ROLES = ('laptop', 'primary', 'secondary')
SEEDS, STEPS = range(10), 30
HOME = {'L3': (1, '3'), 'P3': (2, '3'), 'P4': (2, '4'), 'S4': (3, '4'), 'F2': (3, '2')}


def config(count, mark):
    names = ', '.join(f'"{n + 1}"' for n in range(count))
    return f'''
config("easymotion.font", "{mark}")
profile("default", {{show = {{duration_ms = 0}}, hide = {{duration_ms = 0}}, geometry = {{duration_ms = 0}}}})
for i, name in ipairs({{"laptop", "primary", "secondary"}}) do
    local id = "unknown:unknown:HEADLESS-" .. i
    monitor(id, {{pos = {{(i - 1) * 1280, 0}}, desktop = {{{names}}}}})
    role(name, {{identity = id, policy = i == 1 and "park" or "collapse", fallback = i == 3 and "primary" or "laptop"}})
end
for i = 1, 5 do
    local n = tostring(i)
    group(n, {{laptop = n, primary = n, secondary = n}})
end
'''


class Walk:
    def __init__(self, runtime, seed):
        self.env = headless_env(runtime, WLR_HEADLESS_OUTPUTS='1', SHALE_CHECK_MODEL='1')
        self.random, self.steps, self.mark, self.count = random.Random(seed), [], 0, 4
        write_config(self.env, config(self.count, 'start'))
        self.server = start_shale(self.env, Path(runtime, 'shale.log'))
        self.exist, self.on = [1], {1}  # outputs of the backend, oldest first; the enabled ones
        self.parked = False  # the laptop is off and no output has taken its windows
        self.clients = []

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
        elif not self.on and 1 not in now:
            self.parked = False  # the first output after none takes the ring of the laptop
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
        write_config(self.env, config(self.count, f'm{self.mark}'))
        self.server.send_signal(signal.SIGUSR1)
        wait_until(lambda: self.ipc('config', 'easymotion.font').strip() == f'm{self.mark}', 5, 'the reload')

    def step(self):
        moves = [('reload', self.reload)]
        moves += [(f'on {n}', lambda n=n: self.switch(n, True)) for n in self.exist if n not in self.on]
        if len(self.on) > 1:
            moves += [(f'off {n}', lambda n=n: self.switch(n, False)) for n in self.on]
        if len(self.exist) < 3:
            moves += [('plug', self.plug)] * 2
        if self.exist:
            moves += [('unplug', self.unplug)] * 2
        name, move = self.random.choice(moves)
        self.steps.append(name)
        move()
        self.check()

    def check(self):
        live, want = self.live(), [str(n + 1) for n in range(self.count)]
        for n, monitor in live.items():
            ring = self.ipc('query', '-D', '-m', monitor['name']).split()
            own = ring if len(self.on) == 3 else ring[:len(want)]
            assert own == want, f'ring of {ROLES[n - 1]}: {ring}'
        self.check_windows(None)
        if live:
            number = self.random.choice(sorted({desktop for _, desktop in HOME.values()}))
            self.steps.append(f'super+{number}')
            self.ipc('group', '-a', number)
            self.check_windows(number)

    def check_windows(self, shown):
        windows, live = {w['app_id']: w for w in self.query('--windows')}, self.live()
        assert windows.keys() == HOME.keys(), f'windows {sorted(windows)}'
        names = [m['name'] for m in live.values()]
        for app, (n, desktop) in HOME.items():
            w = windows[app]
            where = f'{app} is on {w["monitor"]["name"]}/{w["desktop"]["name"]}, visible {w["visible"]}'
            if n in live:
                assert (w['monitor']['name'], w['desktop']['name']) == (live[n]['name'], desktop), where
            # A laptop that parks hides its windows, also the ones that merged into it.
            hidden = self.parked and w['monitor']['name'] not in names
            if shown is not None and not hidden:
                assert w['visible'] == (desktop == shown), f'{where}, want desktop {shown}'
        focused = [w for w in windows.values() if w['focused']]
        assert len(focused) <= 1 and all(w['visible'] for w in focused), f'focus {focused}'
        if live:
            name = self.ipc('query', '-M', '-m', 'focused').strip()
            assert name in names, f'focused monitor {name}'
            on_screen = [w for w in windows.values() if w['visible'] and w['monitor']['name'] == name]
            assert bool(focused) == bool(on_screen), f'focus {focused}, on screen {on_screen}'

    def run(self):
        self.plug()
        self.plug()
        for app, (n, desktop) in HOME.items():
            self.ipc('desktop', '-f', f'{self.live()[n]["name"]}/{desktop}')
            self.clients.append(subprocess.Popen([self.env['HEADLESS_CLIENT_BIN']], stdout=subprocess.DEVNULL,
                                                 env=self.env | {'SHALE_HEADLESS_APP_ID': app}))
            wait_until(lambda: app in [w['app_id'] for w in self.query('--windows') if w['focused']], 5, app)
            if app.startswith('F'):
                self.ipc('node', '-t', 'floating')
        self.check()
        for _ in range(STEPS):
            self.step()

    def close(self):
        for process in [*self.clients, self.server]:
            process.terminate()
            process.wait(10)


def walk(seed):
    with tempfile.TemporaryDirectory(prefix='shale-walk-') as runtime:
        w = Walk(runtime, seed)
        try:
            w.run()
        except (AssertionError, subprocess.CalledProcessError) as error:
            died = '' if w.server.poll() is None else f' (shale exited {w.server.returncode})'
            return f'seed {seed}: {", ".join(w.steps)}: {error}{died}'
        finally:
            w.close()


failures = [f for f in map(walk, [int(a) for a in sys.argv[1:]] or SEEDS) if f]
assert not failures, '\n'.join(failures)
print('dock walk OK')
