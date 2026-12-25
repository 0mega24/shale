#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""contrib/plugins/swallow: a program that is started from a terminal takes its place, and the terminal comes back. The
terminal here is a test client with a real shell on a pty, and the programs are typed into it. The argument is the half of
the rows: 0 or 1."""
import os
import pty
import shlex
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import Stage  # noqa: E402

CONFIG = '''workspace("one", {"HEADLESS-1"}, {"HEADLESS-2"}) workspace("two", {"HEADLESS-1"})
plugin("swallow", {terminals = {"t", "u", "restored"}, skip = {"tool"}})
layout("rows", function(area, windows)
    local boxes = {}
    for i in ipairs(windows) do
        boxes[i] = {x = 0, y = (i - 1) * area.height / #windows, width = area.width, height = area.height / #windows}
    end
    return boxes
end)
on("window", function(new, old) -- as the plugin restore after a crash
    if new and not old and new.app_id == "restored" then
        shale.run("node", new.id, "-t", "floating")
        shale.run("node", new.id, "-g", "minimized=on")
    end
end)
'''
BESIDE = 'open a; open b; node a -f; term t'
FULL = 'mark; run t p; took p t; keeps t; end p; back t'
ROWS = [
    ('a tile', f'{BESIDE}; {FULL}'),
    ('of its own size', f'{BESIDE}; node t -r 0.3; {FULL}'),
    ('the focus is elsewhere', f'{BESIDE}; node b -f; mark; run t p; took p t; end p; back t'),
    ('the focus goes elsewhere', f'{BESIDE}; mark; run t p; node b -f; end p; back b'),
    ('monocle', f'{BESIDE}; ipc subspace -l monocle; {FULL}'),
    ('pseudo-tiled', f'{BESIDE}; node t -t pseudo_tiled; mark; run t p; stays a b p; end p; back t'),
    ('a layout of the config', f'{BESIDE}; ipc subspace -l rows; {FULL}'),
    *((f'columns: {what}', f'ipc subspace -l columns; {BESIDE}; {steps}{FULL}') for what, steps in (
        ('a column', ''), ('narrow', 'node t -r 0.3; '), ('wide', 'node t -r 0.8; '), ('in a column', 'node t -D a south; node a -r 0.3; '))),
    *((f'a canvas: {what}', f'ipc subspace -l canvas; {BESIDE}; {steps}{FULL}') for what, steps in (
        ('a window', ''), ('narrow', 'node t -r 0.3; '), ('wide', 'node t -r 0.8; '), ('low', 'node t -z bottom 0 -200; '), ('high', 'node a -c; node b -c; gone a; gone b; node t -r 1; node t -z bottom 0 200; '))),
    *((f'a tab, and a new window goes {way}', f'ipc config tabs.enabled true; ipc config tabs.new_window {way}; {BESIDE}; node b --tab a; node t --tab a; tabs a t b; {FULL}; tabs a t b')
      for way in ('join', 'beside')),
    ('tabs, and the terminal is none', f'ipc config tabs.enabled true; {BESIDE}; node b --tab a; node t -f; tabs a b; {FULL}; tabs a b'),
    ('tabs, and the focus is elsewhere', f'ipc config tabs.enabled true; {BESIDE}; node b --tab a; node b -f; mark; run t p; took p t; tabs a b; end p; back t'),
    ('floating', f'{BESIDE}; node t -t floating; node t -v 33 -21; node t -z right -80 0; {FULL}'),
    ('floating, and the program moves', f'{BESIDE}; node t -t floating; mark; run t p; took p t; node p -v 50 60; mark; end p; took t p'),
    ('fullscreen', f'{BESIDE}; node t -t fullscreen; {FULL}'),
    ('maximized', f'{BESIDE}; node t -t maximized; {FULL}; node t -t maximized; is_ t state tiled'),
    ('maximized and fullscreen', f'{BESIDE}; node t -t maximized; node t -t fullscreen; {FULL}'),
    ('floating and maximized', f'{BESIDE}; node t -t floating; node t -v 33 -21; mark; node t -t maximized; run t p; node p -t maximized; took p t; end p; node t -t maximized; back t'),
    *((f'maximized in a {layout}', f'ipc subspace -l {layout}; {BESIDE}; node t -r 0.3; mark; node t -t maximized; run t p; node p -t maximized; took p t; end p; node t -t maximized; back t')
      for layout in ('columns', 'canvas')),
    *((f'fullscreen in a {layout}', f'ipc subspace -l {layout}; {BESIDE}; node t -r 0.3; mark; node t -t fullscreen; run t p; node p -t fullscreen; took p t; end p; node t -t fullscreen; back t')
      for layout in ('columns', 'canvas')),
    ('the program ends in fullscreen', f'{BESIDE}; mark; run t p; node p -t fullscreen; end p; back t'),
    ('with &', f'{BESIDE}; run t p &; stays a b t p'),
    ('in a session of its own', f'{BESIDE}; run t p setsid; stays a b t p'),
    ('in the pipe of a script', f'{BESIDE}; mark; run t p script; took p t; end p; back t'),
    ('two programs', f'{BESIDE}; mark; run t p both q; stays a b p q; end p; stays a b q; took q t; end q; back t'),
    ('one with & and one without', f'{BESIDE}; run t p &; mark; run t q; took q t; end p; stays a b q; end q; stays a b t'),
    ('the terminal closes first', f'{BESIDE}; mark; run t p; node t -k; gone t; took p t; end p; stays a b'),
    ('a terminal in a terminal', f'{BESIDE}; mark; run t u terminal; took u t; mark; run u p; took p u; end p; back u; end u; stays a b t'),
    ('two terminals of one process', f'{BESIDE}; t: open u; node t -f; {FULL}; node u -f; mark; run t p; took p u; end p; back u'),
    ('no room beside it', f'{BESIDE}; ipc config layout.min_window_width 400; ipc config layout.min_window_height 400; run t p; stays a b t p; is_ p state floating'),
    ('columns over two monitors', f'ipc config layout.span true; ipc config layout.default columns; {BESIDE}; open c; node t -f; {FULL}; node a -f; mark; run t p; took p t; end p; back t'),
    ('two monitors', f'{BESIDE}; ipc monitor -f HEADLESS-2; open c; mark; run t p; took p t; end p; back t'),
    ('the user shows the terminal', f'{BESIDE}; run t p; node t -f; stays a b p t; is_ t state tiled; end p; stays a b t'),
    ('the program goes to another workspace', f'{BESIDE}; run t p; node p -w two; ipc subspace -f two; mark; end p; took t p'),
    ('a dialog', f'{BESIDE}; run t p dialog; stays a b t p'),
    ('a program in the list skip', f'{BESIDE}; run t tool; stays a b t tool'),
    ('the process of a window', 'open a; pid a; x11 x; pid x'),
    ('no terminal', f'{BESIDE}; term x; run x p; stays a b t x p'),
    ('X11', f'{BESIDE}; mark; run t p x11; took p t; end p; back t'),
    ('a reload', f'{BESIDE}; mark; run t p; reload; took p t; end p; back t'),
    ('a restart of shale', 'open restored; is_ restored visible True; is_ restored state tiled'),
    ('a reload while it floats', f'{BESIDE}; node t -t floating; mark; run t p; reload; took p t; end p; back t'),
    # The first reload: for 10 ms after it opens, a minimized terminal is one that the plugin restore has brought back.
    ('a reload while the user has minimized the terminal', f'{BESIDE}; reload; node t -t floating; run t p &; node t -g minimized=on; reload; end p; reload; stays a b'),
]


class Desk(Stage):
    def __init__(self):
        super().__init__(CONFIG)
        shutil.copytree(ROOT/'contrib/plugins', self.path/'config/shale/plugins')
        self.shells, self.programs = {}, {}

    def x11(self, name):
        self.x11_display()
        self.open(name, program='X11_TEST_CLIENT_BIN')

    def pid(self, name):
        got = self.windows()[name]['pid']
        assert got == self.named[name].process.pid, f'the process of {name} is {got}'

    def shell(self, name):
        """The words of a program with a shell in it, as a terminal has one, and a window."""
        self.shells[name], slave = pty.openpty()
        # The shims are for shale. A setsid that is not from Nix does not start with them.
        return ['bash', '-c', 'LD_PRELOAD= setsid -c bash --norc --noprofile -i <"$0" >"$0" 2>&1 & exec "$WAYLAND_CLIENT_BIN"', os.ttyname(slave)]

    def term(self, name):
        self.x11_display()
        process = subprocess.Popen(self.shell(name), env=self.env, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.named[name] = self.client(process=process)
        self.named[name]('open', name)
        self.wait(lambda: name in self.windows(), name)

    def run(self, shell, name, how='', other=''):
        """Types a command with a window of that name, or with two."""
        programs = {name: 'X11_TEST_CLIENT_BIN' if how == 'x11' else 'WAYLAND_CLIENT_BIN'} | ({other: 'WAYLAND_CLIENT_BIN'} if other else {})
        words = []
        for each, program in programs.items():
            os.mkfifo(self.path/each)
            words.append(f'"${program}" <{self.path/each} >/dev/null')
        line = {'&': f'{words[0]} &', 'setsid': f'setsid {words[0]}', 'script': f'bash -c \'{words[0]}\' | cat',
                'both': ' | '.join(words), 'terminal': f'{shlex.join(self.shell(name))} <{self.path/name} >/dev/null'}.get(how, words[0])
        os.write(self.shells[shell], line.encode() + b'\n')
        for each in programs:
            self.programs[each] = os.open(self.path/each, os.O_RDWR)  # does not wait for a program that does not start
            os.write(self.programs[each], f'open {each}{" fixed" * (how == "dialog")}\n'.encode())
            self.wait(lambda each=each: each in self.windows(), f'the window {each}')

    def end(self, name):
        os.close(self.programs.pop(name))
        os.unlink(self.path/name)
        self.gone(name)

    def gone(self, name):
        self.wait(lambda: name not in self.windows(), f'the end of {name}')

    def tabs(self, *names):
        windows = {w['id']: name for name, w in self.windows().items()}
        self.until(lambda: [windows[tab['id']] for tab in sorted(self.state().tabs.values(), key=lambda tab: tab['order'])] == [*names], f'the row {names}')

    def mark(self):
        self.before = self.look()

    def look(self):
        """Each window that is not minimized, with its state and box."""
        windows = self.windows()
        self.focus = next((name for name, w in windows.items() if w['id'] == self.stream.focus['window']), None)
        return {name: [w['state'], w['fullscreen'], w['maximized'], w['subspace']['name'], *w['box'].values()] for name, w in windows.items()
                if 'minimized' not in w['flags']}

    def same(self, want, focus):
        """The columns and a canvas can show another part than before: then all windows moved alike."""
        def flat(look):
            x, y = look[focus][4:6]
            return {name: [*w[:4], w[4] - x, w[5] - y, *w[6:]] for name, w in look.items()}
        self.until(lambda: focus in self.look() and flat(self.look()) == flat(want) and self.focus == focus,
                   lambda: f'\n  {want}, focus {focus}, not\n  {self.look()}, focus {self.focus}')

    def took(self, name, shell):
        """The program is where the terminal was, and nothing else has changed."""
        want = dict(self.before)
        want[name] = want.pop(shell)
        self.same(want, name)

    def keeps(self, name):
        """A minimized terminal keeps its size, so its text does not wrap anew."""
        self.until(lambda: [*self.windows()[name]['box'].values()][2:] == self.before[name][6:], lambda: f'{name}: {self.windows()[name]["box"]}')

    def back(self, focus):
        self.same(self.before, focus)

    def stays(self, *names):
        assert set(self.look()) == set(names), self.look()

    def reload(self):
        self.signal(signal.SIGUSR1)
        time.sleep(.1)  # the plugin looks 10 ms after it


def main():
    wrong = []
    for what, steps in ROWS[int(sys.argv[1])::2]:
        try:
            with Desk() as stage:
                stage.do(steps)
                assert not stage.config_errors(), stage.config_errors()
        except AssertionError as error:
            wrong.append(f'{what}: {error}')
    assert not wrong, '\n' + '\n'.join(wrong)


main()
