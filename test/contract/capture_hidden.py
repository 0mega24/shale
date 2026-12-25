#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A captured window keeps drawing when it is hidden between its commit and the next frame of its monitor
(shale-abk6.11). It draws as a browser does, one frame for each frame callback, so it stands still for ever when
nobody answers."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import Stage  # noqa: E402
from wire import Wire  # noqa: E402

BOTH = 'monitors SIGUSR2 1; monitors SIGUSR2 2; modes'
ROWS = [  # what hides it, the steps, and the steps back
    ('a row that moves on', 'node cover -f', 'node a -f'),
    ('another subspace', 'ipc subspace -f other', 'ipc subspace -f home'),
    ('the hidden flag', 'node a -g hidden=on', 'node a -g hidden=off'),
    ('a move to a hidden subspace', 'node a -w HEADLESS-1/other', 'node a -w HEADLESS-1/home'),
    ('a fullscreen window', 'node cover -t fullscreen', 'node cover -t tiled'),
    ('the scratchpad', 'ipc scratchpad hide', 'ipc scratchpad toggle last'),
    ('an unplug of all monitors', 'monitors SIGHUP 1; monitors SIGHUP 0', BOTH),
    ('power off', 'power 0', 'power 1'),
    ('power off with a fade', 'ipc config idle.power_fade_duration_ms 50; power 0',
     'power 1; ipc config idle.power_fade_duration_ms 0'),
    ('an unplug that parks it', 'monitors SIGHUP 1', 'monitors SIGUSR2 2; modes'),
    ('its monitor disabled', 'ipc monitor HEADLESS-2 --enabled false', 'ipc monitor HEADLESS-2 --enabled true')]
BEFORE = {'a row that moves on': 'ipc subspace -l scroll; node a -r 1; node cover -r 1; node a -f',
          'another subspace': 'ipc subspace -l tiled', 'the scratchpad': 'node a -f; ipc scratchpad move; ipc scratchpad toggle last',
          'an unplug of all monitors': 'ipc scratchpad move; node a -t tiled',
          'an unplug that parks it': 'node a -m HEADLESS-2 -f'}


class Captured(Stage):
    def modes(self):
        """A headless monitor has no refresh rate until it gets a mode, and then the capture paces the window."""
        for monitor in ('HEADLESS-1', 'HEADLESS-2'):
            self.ipc('monitor', monitor, '--mode', '1280x720@60')

    def power(self, mode):
        """Of each monitor."""
        for power in 'pq':
            self.wire(f'{power}.set_mode', mode)
            self.wire('expect', f'{power}.mode', mode)

    def tool(self):
        self.wire = Wire(self)
        for step in ('bind m zwlr_output_power_manager_v1', 'bind o wl_output', 'bind r wl_output 1',
                     'm.get_output_power p o', 'm.get_output_power q r', 'expect q.mode 1'):
            self.wire(*step.split(' '))


WORKSPACES = 'workspace("home", {"HEADLESS-1"}) workspace("other", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})\n'
with Captured(WORKSPACES + 'config("idle.power_fade_duration_ms", 0)\n') as stage:
    stage.do('modes')
    stage.open('cover')
    window = stage.open('a')
    stage.hand('capture', 'a')
    stage.do('open gone; ipc overview open; gone: close gone; ipc overview close')  # its card asked for frames too

    def frame(what):
        stage.wait(lambda: window.take('frame a'), f'a frame of the window: {what}')
    for what, hide, back in ROWS:
        stage.do(BEFORE.get(what, ''))
        if what == 'power off':
            stage.tool()  # shale gives the power of a monitor to one tool only
        for _ in range(4):
            window('draw', 'a')
            stage.do(hide)
            frame(what)
            window('draw', 'a')
            frame(f'{what}, and it draws again')
            stage.do(back)
    # a browser draws its video on a subsurface
    wire = Wire(stage)
    for step in ('window v', 'bind c wl_subcompositor', 'surface b', 'c.get_subsurface u b v', 'u.set_desync',
                 'buffer red 20 20', 'b.attach red 0 0', 'b.commit', 'v.commit'):
        wire(*step.split(' '))
    stage.hand('capture', 'v')
    for _ in range(4):
        wire('b.frame', 'done')
        wire('b.damage', '0', '0', '9', '9')
        wire('b.commit')
        stage.do('node v -g hidden=on')
        wire('expect', 'done.done', '*')
        stage.do('node v -g hidden=off')
    assert not any('capture-stopped' in event for event in stage.hand.events), stage.hand.events
