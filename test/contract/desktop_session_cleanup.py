#!/usr/bin/env python3
"""A failed DesktopSession start must stop every process it started (shale-bf9.30), and the input driver
starts only when shale answers (shale-rzt)."""
import os
import shutil
import signal
import sys
import threading
import types
os.environ['INPUT_DRIVER_BIN'] = shutil.which('false')  # the driver exits before it prints 'ready'
try:
    import PIL.Image  # noqa: F401
except ImportError:  # this test never captures, so it must not skip where Pillow is missing (CI)
    sys.modules['PIL'] = types.SimpleNamespace(Image=None)
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import DesktopSession  # noqa: E402

started = []


class BusySession(DesktopSession):
    """shale stands still for a second after its start, as in the first software frames under load."""
    def wait(self, condition, timeout=15):
        super().wait(condition, timeout)
        os.kill(self.compositor.pid, signal.SIGSTOP)
        threading.Timer(1, self.resume).start()

    def resume(self):
        started.extend(p.args[0] for p in self.processes)
        os.kill(self.compositor.pid, signal.SIGCONT)


session = BusySession()
try:
    with session:
        raise SystemExit('FAIL: the session started with a driver that exits')
except AssertionError:
    pass
assert started == ['dbus-daemon', session.env['SHALE_BIN']], f'FAIL: started before shale answers: {started}'
alive = [p.args for p in session.processes if p.poll() is None]
assert len(session.processes) == 3, session.processes
assert not alive, f'FAIL: processes left running: {alive}'
assert not session.path.exists(), f'FAIL: {session.path} was not removed'
print('PASS: failed start stops shale and dbus-daemon')
