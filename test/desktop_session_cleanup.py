#!/usr/bin/env python3
"""A failed DesktopSession start must stop every process it started (shale-bf9.30)."""
import os
import shutil
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
os.environ['INPUT_DRIVER_BIN'] = shutil.which('false')  # the driver exits before it prints 'ready'
from desktop_session import DesktopSession

session = DesktopSession()
try:
    with session:
        raise SystemExit('FAIL: the session started with a driver that exits')
except AssertionError:
    pass
alive = [p.args for p in session.processes if p.poll() is None]
assert len(session.processes) == 3, session.processes
assert not alive, f'FAIL: processes left running: {alive}'
assert not session.path.exists(), f'FAIL: {session.path} was not removed'
print('PASS: failed start stops shale and dbus-daemon')
