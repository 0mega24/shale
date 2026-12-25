#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""An urgent window that gets the focus without a choice of the user keeps its mark and shows it, until a key, a button, the wheel
or a move of the pointer goes to it, or a command names it (shale-t26a.23).

urgent.py ways|ends"""
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import FAKES, HANG, Stage  # noqa: E402
from wire import Wire  # noqa: E402

URGENT, FOCUSED = 'ff0000', '00ff00'
CONFIG = '''config{["animation.profile"] = "none", urgent_border_color = "#FF0000", focused_border_color = "#00FF00", normal_border_color = "#0000FF",
       ["gestures.follow"] = true}
workspace("one", {"HEADLESS-1"}) workspace("two", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})
bind("super+t", "true")
'''
AWAY = 'node b -w two; ipc subspace -f one; node a -f; node b -g urgent=on; '  # a has the focus, b waits on another workspace
SWIPE = 'fake swipe begin 3; fake swipe update -400 0 900; fake swipe update -400 0 920; fake swipe end 1300'
# How b gets the focus: nobody named it.
WAYS = [
    ('its workspace shows', f'{AWAY}ipc subspace -f two'),
    ('on all monitors', f'{AWAY}ipc workspace -a two'),
    ('a bar shows its workspace', f'{AWAY}bar two'),
    ('its workspace shows in the Overview', f'{AWAY}ipc overview open; ipc subspace -f two; ipc overview close'),
    ('the window before it closes', 'node b -w one; open d; node b -g urgent=on; node a -w two; close d'),
    ('the window before it goes to another workspace', 'node b -w one; node a -f; node b -g urgent=on; node a -w two'),
    ('its monitor gets the focus', 'node b -w side; ipc subspace -f one; node a -f; node b -g urgent=on; ipc monitor -f HEADLESS-2'),
    ('its monitor is plugged in again', 'node b -w side; node b -f; monitors SIGHUP 1; node a -f; node b -g urgent=on; monitors SIGUSR2 2; ipc monitor -f HEADLESS-2'),
    ('the lock ends', 'node a -w two; node b -w one; node b -f; hand: lock; heard hand locked; node b -g urgent=on; hand: unlock'),
] + ([('the fingers go to its workspace', f'{AWAY}{SWIPE}'),
      ('the fingers go along a row of columns', 'node a -w one; node b -w one; ipc subspace -f one; ipc subspace -l scroll; node a -r 1; node b -r 1; node a -f; '
       f'node b -g urgent=on; {SWIPE}')] if FAKES else [])
# What ends the mark once it has the focus.
ENDS = [
    ('a key', 'key 30'), ('a click', 'click'), ('the wheel', 'scroll'), ('a move of the pointer in it', 'move 650 360'),
    ('a command that names it', 'node b -f'), ('a direction', 'node a -w two; node a -f; node b -g urgent=on; ipc node -f west'),
    ('a move of a pointer that it holds', 'b: listen pointer; b: lock-pointer b; heard b locked-pointer b; pointer_by 5 0; b: free'),
    ('its entry in a task bar', 'task b'), ('its card in the Overview', 'ipc overview open; card b'),
] + ([('a finger', 'fake panel HEADLESS-1; fake touch down 7 .5 .5; fake touch up 7'), ('a pen', 'fake pen in .25 .5')] if FAKES else [])
# And what does not: none of it goes to the window.
STAYS = [
    ('a move of the pointer elsewhere', 'move 1900 30'), ('a modifier alone', 'key 125'), ('a key of a binding', 'chord'),
    ('to another workspace and back', 'ipc subspace -f one; ipc subspace -f two'), ('it is asked again', 'node b -g urgent=on'),
]


class Urgent(Stage):
    border = 8

    def tasks(self):
        """A bar, with the list of the windows and of the workspaces, and a wheel."""
        self.wire = Wire(self)
        for step in ('bind s wl_seat', 'bind w ext_workspace_manager_v1', 'bind t zwlr_foreign_toplevel_manager_v1',
                     'bind v zwlr_virtual_pointer_manager_v1', 'v.create_virtual_pointer s p'):
            self.wire(*step.split())
        self.entries = {words[1]: words[0].rsplit('.', 1)[0] for words in map(str.split, self.wire.events)
                        if len(words) == 2 and words[0].endswith(('.name', '.app_id'))}

    def bar(self, name):
        self.wire(f'{self.entries[name]}.activate')
        self.wire('w.commit')

    def task(self, name):
        self.wire(f'{self.entries[name]}.activate', 's')

    def scroll(self):
        self.wire('p.axis', '0', '0', '15')
        self.wire('p.frame')

    def card(self, name):
        self.ipc('overview', 'select', self.windows()[name]['id'])
        self.key(28)
        self.ipc('overview', 'close')

    def click(self):
        self.press()
        self.release()

    def chord(self):
        self.hand('modifiers', '64')
        self.key(20)
        self.hand('modifiers', '0')

    def close(self, name):
        self.named[name]('close', name)
        self.until(lambda: name not in self.windows(), f'{name} to close')

    def marked(self, want, what):
        """The flag, and the border of b, which has the focus."""
        self.settle()
        self.still()
        b = self.windows()['b']
        box, monitor = b['box'], b['monitor']['connector']
        color = self.look(monitor, box['x'] % 1280 + 2, box['y'] + 300, 3, 8)
        got = b['focused'], 'urgent' in b['flags'], color
        return [] if got == (True, want, URGENT if want else FOCUSED) else [f'{what}: focus, mark and border are {got}']


def start(stage):
    stage.move(640, 360)  # it rests over b then, and that is no move into it
    for name in 'b', 'a':
        stage.do(f'ipc node {stage.windows()[name]["id"]} -g urgent=off -t tiled')
    stage.do('ipc subspace -f side; ipc subspace -f one; ipc subspace -l tiled; node a -w one')


def ways(stage):
    wrong = []
    for what, steps in WAYS:
        start(stage)
        stage.do(steps)
        wrong += stage.marked(True, what)
        stage.key(30)
        wrong += stage.marked(False, f'{what}, and a key')
    return wrong


def ends(stage):
    wrong = []
    for want, cases in (False, ENDS), (True, STAYS):
        for what, steps in cases:
            start(stage)
            stage.do(f'{AWAY}ipc subspace -f two')
            wrong += (before := stage.marked(True, f'{what}, before it'))
            if not before:
                stage.do(steps)
                wrong += stage.marked(want, what)
    return wrong + x11(stage)


def x11(stage):
    """A toolkit takes its request back as soon as it has the focus."""
    start(stage)
    stage.do('node b -w one; node a -f')
    stage.x11_display()
    stage.open('x', program='X11_TEST_CLIENT_BIN')
    wrong = []

    def tool(*words):
        subprocess.run(['xdotool', *words, stage.x_id('x', 'x')], env=stage.env, check=True, timeout=HANG)
        stage.settle()

    def urgent():
        return 'urgent' in stage.windows()['x']['flags']
    stage.do('node x -w two; ipc subspace -f one; node a -f')
    tool('windowstate', '--add', 'DEMANDS_ATTENTION')
    stage.until(urgent, 'x to be urgent')
    tool('windowstate', '--remove', 'DEMANDS_ATTENTION')
    stage.until(lambda: not urgent(), 'the end of the request of a window without the focus')
    tool('windowstate', '--add', 'DEMANDS_ATTENTION')
    stage.until(urgent, 'x to be urgent again')
    stage.do('ipc subspace -f two')
    for what, words in ('takes its request back', ('windowstate', '--remove', 'DEMANDS_ATTENTION')), ('asks again', ('set_window', '--urgency', '1')):
        tool(*words)
        if not (urgent() and stage.windows()['x']['focused']):
            wrong.append(f'an X11 window with the focus that {what} has no mark')
    stage.key(30)
    stage.until(lambda: not urgent(), 'the key to end the mark of x')
    return wrong


with Urgent(CONFIG) as stage:
    stage.named['hand'] = stage.hand
    for name in 'a', 'b':
        stage.open(name)
    stage.tasks()
    wrong = {'ways': ways, 'ends': ends}[sys.argv[1]](stage)
assert not wrong, '\n' + '\n'.join(wrong)
