#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A capture of a monitor or a window: it works while nothing draws, a hidden window draws for it, and it ends with its
window. capture_hidden.py has the window that hides during a capture, private.py what is in the picture."""
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG  # noqa: E402
from stage import Stage  # noqa: E402

with Stage('workspace("home", {"HEADLESS-1"}) workspace("away", {"HEADLESS-1"})') as stage:
    def tool(program, *args):
        done = subprocess.run([os.environ[program], *args], env=stage.env, stdout=subprocess.PIPE, text=True, timeout=HANG)
        assert done.returncode == 0, done
        return done.stdout

    # The monitor stands still for 150 ms before each frame, so only the capture can ask for one.
    frames = tool('SCREENCOPY_CLIENT_BIN', '--frames', '8', '150').count('captured ')
    assert frames == 8, frames
    assert 'captured-output 1280x720' in tool('EXT_IMAGE_COPY_CLIENT_BIN', '--output')

    # A recording that goes on when its monitor becomes a mirror, and that missed the last frame before all stood still
    recording = subprocess.Popen([os.environ['EXT_IMAGE_COPY_CLIENT_BIN'], '--output', '--frames', '2'], env=stage.env, text=True,
                                 stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    try:
        assert recording.stdout.readline() == 'frame 1\n'
        stage.do('ipc monitor HEADLESS-2 -f; ipc monitor HEADLESS-1 --mirror HEADLESS-2')
        stage.until(lambda: stage.query('--perf')['monitors']['HEADLESS-1']['mirror_frames'], 'a frame of the mirror')
        stage.still()
        recording.communicate('\n', timeout=HANG)
        assert recording.returncode == 0, recording.returncode
    finally:
        recording.kill()
    stage.do('ipc monitor HEADLESS-1 --mirror off; ipc monitor HEADLESS-1 -f')

    # The Overview asks for the frames of a hidden window as a capture does (shale-2cc.13).
    stage.open('a', 'states')
    stage.forget()
    stage.do('ipc subspace -f away')
    stage.expect('hidden', a='suspended')
    recorder = stage.client()
    recorder('capture', 'a')
    stage.expect('captured', a='resumed')
    stage.wait(lambda: 'captured a' in recorder.events, 'a picture of a hidden window')
    recorder.kill()
    stage.expect('captured no more', a='suspended')
    stage.do('ipc overview open')
    stage.expect('its card is shown', a='resumed')
    stage.do('ipc overview close')
    stage.expect('and is not', a='suspended')

    stage.hand('capture', 'a')
    stage.do('a: close a')
    stage.wait(lambda: 'capture-stopped a' in stage.hand.events, 'the end of the capture')
    # shale ends while one runs
    stage.open('b')
    stage.hand('capture', 'b')
    stage.wait(lambda: 'captured b' in stage.hand.events, 'a picture')
