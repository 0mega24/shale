#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Xwayland hangs. wlroots waits for its answer inside an event, so shale would stand for good: it ends Xwayland after
about 10 s, and all but the X11 programs lives. It ends no Xwayland that nothing waits for, and none that goes on in time."""
import os
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, own_processes  # noqa: E402
from stage import Stage  # noqa: E402

LIMIT = 8, 16  # seconds: it looks every 2 s, and the machine can be busy


def servers():
    return [pid for pid, name in own_processes().items() if name == 'Xwayland']


class Hang(Stage):
    def __enter__(self):
        super().__enter__()
        self.x11_display()
        self.open('W', 'pointer')
        self.open('P', program='X11_TEST_CLIENT_BIN')
        self.xwayland, = servers()
        return self

    def __exit__(self, *error):
        try:
            return super().__exit__(*error)
        finally:
            for pid in servers():  # a stopped one would stay after the test
                os.kill(pid, signal.SIGKILL)

    def stands(self, *command):
        """X has told shale of a change, and hangs before shale asks about it."""
        self.settle()
        os.kill(self.server.pid, signal.SIGSTOP)
        self.named['P'](*command)
        self.x('stop')
        os.kill(self.server.pid, signal.SIGCONT)
        self.since = time.monotonic()

    def took(self):
        """How long until shale answers."""
        while True:
            try:
                self.ipc('query', '-T')
                return time.monotonic() - self.since
            except TimeoutError:  # the limit of one read
                assert time.monotonic() - self.since < HANG, 'shale stands for good'

    def lives(self):
        """This Xwayland, with its window, and nothing is said about it."""
        self.x('go')
        self.settle()
        assert servers() == [self.xwayland] and {'W', 'P'} <= self.windows().keys(), (servers(), self.windows().keys())
        assert self.state().session['xwayland_hangs'] == 0 and 'Xwayland did not respond' not in self.log.read_text(errors='replace')


def freed(stage, count):
    """shale goes on by itself, and only the X11 programs are gone."""
    took = stage.took()
    assert LIMIT[0] < took < LIMIT[1], f'shale stands for {took:.1f} s'
    stage.wait(lambda: stage.state().session['xwayland_hangs'] == count, f'hang {count} in the stream')
    assert stage.log.read_text(errors='replace').count('Xwayland did not respond') == count
    stage.wait(lambda: stage.windows().keys() == {'W'}, 'the end of the X11 windows')
    stage.wait(lambda: not servers(), 'the end of Xwayland')
    stage.move(*stage.at('W'))
    stage.press()
    stage.release()
    stage.wait(lambda: any(event.startswith('press W') for event in stage.named['W'].events), 'a click in the Wayland window')
    stage.named['W'].events.clear()
    stage.open('P', program='X11_TEST_CLIENT_BIN')


def ends(stage):
    # A property of a window, and then a window that opens, with a new Xwayland.
    for count, command in enumerate((('least', 'P', '50', '50'), ('open', 'Q')), 1):
        stage.stands(*command)
        if count == 2:  # the kernel starts the wait again, by another call
            time.sleep(1)
            os.kill(stage.server.pid, signal.SIGSTOP)
            os.kill(stage.server.pid, signal.SIGCONT)
        freed(stage, count)


def full(stage):
    """shale only sends, as in a drag of an X11 window, until the socket is full."""
    stage.node('P', '-t', 'floating')
    window = stage.windows()['P']['id']
    stage.settle()
    stage.x('stop')
    for move in range(20000):
        stage.since = time.monotonic()
        try:
            stage.ipc('node', window, '-v', 1 - move % 2 * 2, 0)
        except TimeoutError:
            return freed(stage, 1)
    raise AssertionError('shale never waits for room in the socket')


def idle(stage):
    """Nothing waits for X, so it can hang as long as it wants."""
    stage.settle()
    stage.x('stop')
    time.sleep(LIMIT[1])  # shale has nothing to do in this time
    stage.since = time.monotonic()
    assert stage.took() < 2, 'shale waits for X'
    stage.lives()


def late(stage):
    """X goes on after 5 s, three times: the waits do not add up."""
    for size in '50', '60', '70':
        stage.stands('least', 'P', size, size)
        time.sleep(5)
        stage.x('go')
        assert stage.took() >= 5, 'shale did not wait for X'
    stage.lives()


def asleep(stage):
    """shale stops in the wait, as in a debugger: that time does not count. The kernel starts its wait again."""
    stage.stands('least', 'P', '50', '50')
    time.sleep(3)
    os.kill(stage.server.pid, signal.SIGSTOP)
    time.sleep(LIMIT[1])
    os.kill(stage.server.pid, signal.SIGCONT)
    time.sleep(2)
    stage.x('go')
    assert stage.took() >= 5 + LIMIT[1], 'shale did not wait for X'
    stage.lives()


with Hang() as hang:
    {'ends': ends, 'full': full, 'idle': idle, 'late': late, 'asleep': asleep}[sys.argv[1]](hang)
