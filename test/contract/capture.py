#!/usr/bin/env python3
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
