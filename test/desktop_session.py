"""Isolated compositor, input and capture helpers; never use the outer display."""
import os
from pathlib import Path
import re
import select
import signal
import subprocess
import sys
import tempfile
import time
try:
    from PIL import Image
except ImportError:
    print('SKIP: Pillow (python-pillow) is not installed')
    raise SystemExit(77)


def wait_until(predicate, timeout=10, desc='condition'):
    """Poll until predicate() is truthy; fail with desc (text or callable) at the deadline. Returns its value."""
    deadline = time.monotonic() + timeout
    while True:
        value = predicate()
        if value:
            return value
        assert time.monotonic() < deadline, 'timed out after %ss waiting for %s' % (timeout, desc() if callable(desc) else desc)
        time.sleep(.02)


class DesktopSession:
    def __init__(self, config='', directory=None):
        self.temporary = tempfile.TemporaryDirectory(prefix='shale-desktop-repair-') if directory is None else None
        self.path = Path(self.temporary.name if self.temporary else directory)
        self.path.mkdir(parents=True, exist_ok=True)
        self.path.chmod(0o700)
        root = Path(__file__).resolve().parents[1]
        self.env = dict(os.environ, XDG_RUNTIME_DIR=str(self.path),
                        XDG_CONFIG_HOME=str(self.path/'config'), XDG_CACHE_HOME=str(self.path/'cache'),
                        XDG_DATA_HOME=str(self.path/'data'), XDG_STATE_HOME=str(self.path/'state'),
                        WAYLAND_DISPLAY='wayland-0', WLR_BACKENDS='headless', WLR_RENDERER='gles2',
                        WLR_HEADLESS_OUTPUTS='3', WLR_LIBINPUT_NO_DEVICES='1', SHALE_SESSION='0')
        self.env.pop('DISPLAY', None)
        self.env.pop('SHALE_SESSION', None)
        self.env['SHALE_BIN'] = self.env.get('SHALE_BIN', str(root/'build/src/shale'))
        self.env['SHALEC_BIN'] = self.env.get('SHALEC_BIN', str(root/'build/shalec/shalec'))
        self.env['INPUT_DRIVER_BIN'] = self.env.get('INPUT_DRIVER_BIN', str(root/'build/test/wayland_input_driver'))
        self.processes = []
        self.streams = []
        target = self.path/'config/shale/init.lua'
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(config)

    def start(self, args, label, pipe=False, extra=None):
        path = self.path/(label+'.log')
        stream = path.open('w')
        self.streams.append(stream)
        p = subprocess.Popen(args, env=self.env | (extra or {}), text=True,
                             stdin=subprocess.PIPE if pipe else subprocess.DEVNULL,
                             stdout=subprocess.PIPE if pipe else stream, stderr=stream,
                             start_new_session=True)
        self.processes.append(p)
        return p, path

    def wait(self, condition, timeout=15):
        wait_until(condition, timeout)  # __exit__ prints the logs on failure

    def __enter__(self):
        try:
            return self.start_session()
        except BaseException:
            self.__exit__(*sys.exc_info())  # Python calls __exit__ only after __enter__ returns
            raise

    def start_session(self):
        bus, _ = self.start(['dbus-daemon','--session','--nofork','--print-address=1'], 'bus', pipe=True)
        assert select.select([bus.stdout], [], [], 5)[0]
        self.env['DBUS_SESSION_BUS_ADDRESS'] = bus.stdout.readline().strip()
        self.compositor, log = self.start([self.env['SHALE_BIN']], 'compositor')
        self.wait(lambda: (self.path/'shale-socket').exists() and re.search(r'xwayland: DISPLAY=(:\d+)', log.read_text()))
        self.env['DISPLAY'] = re.search(r'xwayland: DISPLAY=(:\d+)', log.read_text())[1]
        self.driver, _ = self.start([self.env['INPUT_DRIVER_BIN']], 'input', pipe=True)
        assert select.select([self.driver.stdout], [], [], 5)[0]
        assert self.driver.stdout.readline().strip()=='ready'
        return self

    def input(self, command):
        self.driver.stdin.write(command+'\n')
        self.driver.stdin.flush()
        assert select.select([self.driver.stdout], [], [], 5)[0]
        assert self.driver.stdout.readline().strip()=='done '+command
        time.sleep(.07)  # settle: injected input has no completion signal

    def ipc(self, *args):
        return subprocess.check_output([self.env['SHALEC_BIN'], *args], env=self.env, text=True)

    def capture(self, name):
        path = self.path/(name+'.png')
        subprocess.run(['grim',str(path)], env=self.env, check=True, capture_output=True)
        return Image.open(path).convert('RGB')

    def __exit__(self, kind, value, traceback):
        if kind:
            for path in self.path.glob('*.log'):
                print(path.name, path.read_text()[-2000:])
        for p in reversed(self.processes):
            if p.poll() is None:
                os.killpg(p.pid, signal.SIGTERM)
        for p in reversed(self.processes):
            try:
                p.wait(timeout=4)
            except subprocess.TimeoutExpired:
                os.killpg(p.pid, signal.SIGKILL)
                p.wait()
        for stream in self.streams:
            stream.close()
        if self.temporary:
            self.temporary.cleanup()
