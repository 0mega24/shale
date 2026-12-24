#!/usr/bin/env python3
"""A test that Meson ends on its timeout, and a test that fails, leave no process behind. Each row is one harness
in a child process, with a shale that works, or one that hangs and so takes no SIGTERM. And a test is red when only the end
of shale is wrong."""
import os
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, own_processes  # noqa: E402

ROWS = [(harness, shale, end) for harness in ('session', 'desktop_session')
        for shale in ('works', 'hangs') for end in ('timeout', 'fails')]
HANGS = 'exec sleep 60'
ENDS = {'exec true': None, 'kill -ABRT $$': 'shale ended with status -6', 'exit 3': 'shale ended with status 3', HANGS: 'TimeoutExpired'}


def child(harness, shale, end):
    if harness == 'session':
        from session import Session
        session = Session()
    else:
        from desktop_session import DesktopSession
        session = DesktopSession()
    with session:
        if harness == 'session':
            session.client()('open', 'a')
        if shale == 'hangs':
            os.kill((session.server if harness == 'session' else session.compositor).pid, signal.SIGSTOP)
        (session.path/'bytes.log').write_bytes(b'\xff')  # a log can hold any byte
        assert end == 'timeout', 'it fails'
        print('up', flush=True)
        signal.pause()


def left():
    return {pid: name for pid, name in own_processes().items() if pid != os.getpid()}


def meson_ends(process):
    """As TestSubprocess._kill of Meson: no SIGKILL for the group when its leader ends within half a second."""
    os.killpg(process.pid, signal.SIGTERM)
    try:
        process.wait(.5)
    except subprocess.TimeoutExpired:
        os.killpg(process.pid, signal.SIGKILL)
        process.wait()


def quits(command):
    import session
    with session.Session():
        if command == HANGS:  # the others end by themselves, an abort only after its core dump
            session.HANG = .5


if sys.argv[1:]:
    child(*sys.argv[1:]) if sys.argv[1] != 'quits' else quits(sys.argv[2])
    sys.exit()
failed = []
for row in ROWS:
    process = subprocess.Popen([sys.executable, __file__, *row], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                               start_new_session=True)
    if row[2] == 'timeout':
        assert process.stdout.readline() == b'up\n', f'{row}: no start'
        meson_ends(process)
    process.wait(HANG)
    end = time.monotonic() + HANG  # Xwayland and the clients end after shale; nothing tells when
    while left() and time.monotonic() < end:
        time.sleep(.01)
    if left():
        failed.append(f'{", ".join(row)}: {sorted(left().values())} left')
        for pid in left():
            os.kill(pid, signal.SIGKILL)
with tempfile.TemporaryDirectory() as directory:
    shale = Path(directory, 'shale')
    for command, want in ENDS.items():
        shale.write_text(f'#!/bin/sh\n"{os.environ["SHALE_BIN"]}" "$@"\n{command}\n')
        shale.chmod(0o755)
        done = subprocess.run([sys.executable, __file__, 'quits', command], env=os.environ | {'SHALE_BIN': str(shale)}, stderr=subprocess.PIPE, text=True)
        if (done.returncode != 0) != bool(want) or (want or '') not in done.stderr or bool(want) != ('the end of the shale log' in done.stderr):
            failed.append(f'shale, then {command}: status {done.returncode}, {done.stderr[-500:]}')
assert not failed, '\n'.join(failed)
