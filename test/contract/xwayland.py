#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""An X11 client that shale starts by itself, its capture, its change of role, and Xwayland after a restart, and
its display for other programs."""
import os
import shlex
import signal
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Client  # noqa: E402
from stage import Stage  # noqa: E402
from wire import Wire  # noqa: E402

BORDER = 2  # the probe expects it


class Steps(Client):
    """The steps of x11_client on one new window, XStep. It waits at each 'wait' for go()."""

    def __init__(self, stage, steps):
        self.session, self.events, self.buffer, self.waits = stage, [], b'', []
        words = []
        for word in steps.split():
            words.append('wait-file' if word == 'wait' else word)
            if word == 'wait':
                self.waits.append(stage.path/f'go{len(stage.clients)}-{len(self.waits)}')
                words.append(str(self.waits[-1]))
        self.process = subprocess.Popen([os.environ['X11_CLIENT_BIN'], *words], env=stage.env, stdout=subprocess.PIPE)
        os.set_blocking(self.process.stdout.fileno(), False)
        stage.watch(self.process.stdout, self.read)
        stage.clients.append(self)

    def did(self, step):
        self.session.wait(lambda: self.take(f'step {step}'), f'the step {step}')

    def go(self):
        self.waits.pop(0).touch()

    def end(self, status=0):
        assert self.process.wait(HANG) == status, f'{self.process.args} ended with {self.process.returncode}'


def there(stage, name='XStep', yes=True):
    stage.until(lambda: (name in stage.windows()) == yes, f'the window {name}: {yes}')


def probed(stage):
    """The probe has done its own checks: fullscreen, override-redirect, the floating geometry."""
    stage.until(lambda: (stage.path/'probe').exists() and 'mapped' in (stage.path/'probe').read_text().split(),
                'the end of the checks of XProbe')
    there(stage, 'XProbe')


def corner(stage, x, y):
    stage.until(lambda: [stage.windows()['XStep']['box'][side] for side in 'xy'] == [x, y],
                lambda: f"{x} {y}, not {stage.windows()['XStep']['box']}")


def fills(stage):
    window = stage.windows()['XStep']
    drawn = stage.root(window['id'])['content_size']
    return all(window['box'][side] == drawn[side] + 2 * BORDER for side in ('width', 'height'))


BORDERS = f'config("border_width", {BORDER})\n'
# The other way to start a program; both need the display of Xwayland. A shell runs it, so no shim (LD_PRELOAD).
probe = shlex.quote(os.environ['X11_CLIENT_BIN']) + ' >"$XDG_RUNTIME_DIR/probe"'
LINES = 'workspace("home", {"HEADLESS-1"}) workspace("away", {"HEADLESS-1"}) workspace("right", {"HEADLESS-2"})\n'


def life():
    with Stage(BORDERS, args=('-s', probe), LD_PRELOAD='') as stage:
        probed(stage)

    with Stage(f'autostart([[{probe}]])\n' + BORDERS + LINES, LD_PRELOAD='') as stage:
        probed(stage)
        assert stage.windows()['XProbe']['title'] == 'xwayland-contract'
        capture = subprocess.run([os.environ['EXT_IMAGE_COPY_CLIENT_BIN'], 'XProbe', '--any-size'], env=stage.env,
                                 stdout=subprocess.PIPE, text=True, timeout=HANG, check=True)
        size = stage.root(stage.windows()['XProbe']['id'])['content_size']
        assert f"captured-window {size['width']}x{size['height']} " in capture.stdout, (size, capture.stdout)  # no border
        stage.node('XProbe', '-k')
        there(stage, 'XProbe', False)
        stage.x11_display()

        steps = Steps(stage, 'map wait destroy')
        there(stage)
        stage.until(lambda: fills(stage), lambda: f"a tile full of {stage.windows()['XStep']}")  # to the pixel
        steps.go()
        steps.end()
        there(stage, yes=False)

        # A mapped window leaves the tree when it becomes override-redirect, and comes back. wlroots sees
        # the change with the next configure, so each has a move.
        steps = Steps(stage, 'map wait override-redirect on move 300 300 wait override-redirect off move 200 200 wait destroy')
        there(stage)
        steps.go()
        steps.did('move')
        there(stage, yes=False)
        steps.go()
        steps.did('move')
        there(stage)
        steps.go()
        steps.end()
        there(stage, yes=False)
        steps = Steps(stage, 'override-redirect on map wait override-redirect off move 300 300 wait unmap destroy')
        steps.did('map')
        there(stage, yes=False)
        steps.go()
        there(stage)
        steps.go()
        steps.end()
        there(stage, yes=False)

        # A floating window cannot move itself off every monitor; partly off is its choice
        stage.ipc('rule', '-a', 'XStep', 'state=floating')
        steps = Steps(stage, 'map wait move -5000 -5000 wait move -50 100 wait destroy')
        there(stage)
        assert stage.state().windows[str(stage.windows()['XStep']['id'])]['instance'] == 'step'
        for x, y in (0, 0), (-50 - BORDER, 100 - BORDER):
            steps.go()
            steps.did('move')
            corner(stage, x, y)
        steps.go()
        steps.end()
        there(stage, yes=False)

        # It belongs to the monitor of its centre, also when it moves itself, and stays where it went when subspaces change
        steps = Steps(stage, 'map wait move 900 100 wait move 1100 100 wait move 300 100 wait destroy')
        there(stage)
        for x, subspace in (900, 'home'), (1100, 'right'):
            steps.go()
            steps.did('move')
            for shown in 'away', 'home':
                stage.ipc('subspace', '-f', f'HEADLESS-1/{shown}')
            corner(stage, x - BORDER, 100 - BORDER)
            assert stage.windows()['XStep']['subspace']['name'] == subspace, stage.windows()['XStep']
        # On a hidden subspace it stays there
        stage.node('XStep', '-w', 'away')
        steps.go()
        steps.did('move')
        corner(stage, 300 - BORDER, 100 - BORDER)
        assert stage.windows()['XStep']['subspace']['name'] == 'away', stage.windows()['XStep']
        steps.go()
        steps.end()
        stage.ipc('rule', '-r', 'all')

        for bad in 'nosuchstep', 'override-redirect maybe', 'move 1 x':
            Steps(stage, bad).end(2)

        # Xwayland ends 10 s after its last client and starts again for the next one. That is a new X
        # server: it needs the seat again (clipboard) and has new atom ids. The extra atom makes sure that
        # _NET_FRAME_EXTENTS does not get its old id back by luck.
        stage.until(lambda: 'Restarting Xwayland (lazy)' in stage.log.read_text(errors='replace'), 'the end of Xwayland')
        wire = Wire(stage)
        for step in ('bind s wl_seat', 'bind m ext_data_control_manager_v1', 'm.get_data_device d s'):
            wire(*step.split(' '))
        steps = Steps(stage, f'atom SHALE_SHIFT_ATOM_IDS map extents {BORDER} wait copy from-x11 wait paste from-wayland destroy')
        steps.did('extents')
        # wlroots gives the clipboard only to a focused X11 window
        stage.until(lambda: stage.windows()['XStep']['focused'], 'the focus on XStep')
        steps.go()
        for step in ('expect d.data_offer $o', 'expect d.selection $o', 'pipe r w', '$o.receive text/plain $w',
                     'read $r from-x11\0', 'm.create_data_source x', 'x.offer text/plain', 'd.set_selection x'):
            wire(*step.split(' '))
        steps.go()
        for step in 'expect x.send text/plain $fd', 'write $fd from-wayland\0':
            wire(*step.split(' '))
        steps.end()


def wake():
    """A flush or a reply that wlroots reads can move X events to the queue of xcb, and wlroots reads that queue
    only when more X traffic comes. queue_x11_events.c makes this happen every time."""
    with Stage(LD_PRELOAD=os.environ['QUEUE_X11_EVENTS_SO']) as stage:
        stage.x11_display()
        for steps in ('map wait', 'override-redirect on map sleep 500 override-redirect off move 300 300 wait', 'map wait'):
            client = Steps(stage, steps)  # the first one starts Xwayland, and so does the last one
            there(stage)
            client.go()
            client.end()
            there(stage, yes=False)
            if 'move' in steps:
                stage.until(lambda: 'Restarting Xwayland (lazy)' in stage.log.read_text(errors='replace'), 'the end of Xwayland')


def display():
    """xwayland.enabled, by a command and by a reload: the programs that shale starts and the environment of the session
    have the display while it is on."""
    tools = Path(os.environ['TMPDIR'], 'tools')  # this shale is a session: it must not reach the real user manager
    tools.mkdir()
    for name, script in ('dbus-update-activation-environment', 'echo "$DISPLAY" >>$IMPORTS'), ('systemctl', ''):
        (tools/name).write_text(f'#!/bin/sh\n{script}\n')
        (tools/name).chmod(0o755)
    (tools/'session').write_text('#!/bin/sh\nSHALE_SESSION=$$ exec "$REAL" "$@"\n')  # it is for this process only
    (tools/'session').chmod(0o755)
    imports = tools/'imports'
    real, os.environ['SHALE_BIN'] = os.environ['SHALE_BIN'], str(tools/'session')
    with Stage(LD_PRELOAD='', REAL=real, IMPORTS=str(imports), PATH=f'{tools}:{os.environ["PATH"]}') as stage:
        def started(profile):
            stage.bound.clear()
            stage.ipc('scratchpad', 'toggle', profile)
            stage.wait(lambda: stage.bound, f'the program {profile}')
            return stage.bound[0].decode()

        def reload(line, profile):
            (stage.path/'config/shale/init.lua').write_text(f'{line}\nconfig("scratchpad.command.{profile}", "echo $DISPLAY >$BOUND")')
            stage.signal(signal.SIGUSR1)
            return started(profile)
        name = stage.x11_display()
        stage.until(lambda: len(imports.read_text().split()) == 2, 'an import with the display, and one of the session')
        for value in 'false', 'true':
            stage.ipc('config', 'xwayland.enabled', value)
        stage.until(lambda: imports.read_text().split() == [name] * 3, lambda: f'one more import: {imports.read_text()}')
        got = reload('', 'before'), reload('config("xwayland.enabled", false)', 'off'), reload('', 'on')
        assert got == (name, '', name), got


{'life': life, 'wake': wake, 'display': display}[sys.argv[1]]()
