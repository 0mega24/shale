"""Isolated compositor, input and capture helpers; never use the outer display."""
import json
import os
from pathlib import Path
import re
import select
import signal
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace

from stream import Stream


# Meson ends a test with SIGTERM: leave through __exit__, which stops the programs.
signal.signal(signal.SIGTERM, lambda *_: sys.exit('ended by SIGTERM'))
HANG = 20  # s without an answer: far more than a busy machine needs


def wait_until(predicate, timeout=10, desc='condition'):
    """Poll until predicate() is truthy; fail with desc (text or callable) at the deadline. Returns its value."""
    deadline = time.monotonic() + timeout
    while True:
        value = predicate()
        if value:
            return value
        assert time.monotonic() < deadline, 'timed out after %ss waiting for %s' % (timeout, desc() if callable(desc) else desc)
        time.sleep(.02)


def headless_env(runtime, **extra):
    """Environment for an isolated headless shale in runtime; never the outer display."""
    env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime), XDG_CONFIG_HOME=str(Path(runtime, 'config')),
               WAYLAND_DISPLAY='wayland-0', WLR_BACKENDS='headless', WLR_RENDERER='gles2',
               WLR_LIBINPUT_NO_DEVICES='1', SHALE_CHECK_MODEL='1')
    for name in ('DISPLAY', 'SHALE_STREAM'):
        env.pop(name, None)
    env.update(extra)
    return env


def write_config(env, text):
    """Write init.lua in the env's XDG_CONFIG_HOME. Returns its path."""
    path = Path(env['XDG_CONFIG_HOME'], 'shale/init.lua')
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    return path


def read_state(env):
    """The state of the shale of this environment."""
    stream = Stream(SimpleNamespace(path=Path(env['XDG_RUNTIME_DIR'])))
    stream.apply()
    stream.close()
    return stream


def wait_answer(env):
    """Wait until shale answers. After its start it draws the first frames, which takes seconds with the
    software renderer on a busy machine, and a client that starts then uses up its own timeout (shale-rzt)."""
    subprocess.run([env['SHALEC_BIN'], 'query', '-T'], env=env, check=True, stdout=subprocess.DEVNULL, timeout=20)


def start_shale(env, log, args=()):
    """Start shale with its output in log and wait until it answers. Fails with the log tail if shale exits."""
    with open(log, 'w') as stream:
        server = subprocess.Popen([env['SHALE_BIN'], *args], env=env, stdin=subprocess.DEVNULL,
                                  stdout=stream, stderr=subprocess.STDOUT)
    def up():
        assert server.poll() is None, Path(log).read_text()[-4000:]
        return Path(env['XDG_RUNTIME_DIR'], 'shale-stream').exists()
    try:
        wait_until(up, 10, 'shale-stream')
        wait_answer(env)
    except BaseException:
        server.kill()
        server.wait()
        raise
    return server


def capture(env, output=None, path=None):
    """One grim frame as (width, height, RGB bytes), of one output or all; also saved to path as PPM."""
    data = subprocess.run(['grim', '-t', 'ppm', *(['-o', output] if output else []), '-'], env=env,
                          check=True, capture_output=True, timeout=10).stdout
    if path:
        Path(path).write_bytes(data)
    # grim writes P6\n<w> <h>\n255\n; split() alone would also eat whitespace-valued pixel bytes.
    magic, size, maximum, pixels = data.split(b'\n', 3)
    width, height = size.split()
    assert magic == b'P6' and maximum == b'255', data[:32]
    width, height = int(width), int(height)
    assert len(pixels) == width * height * 3, (width, height, len(pixels))
    return width, height, pixels


def pixel(frame, x, y):
    """The (r, g, b) of one pixel of a capture() frame."""
    width, _, pixels = frame
    offset = (y * width + x) * 3
    return tuple(pixels[offset:offset + 3])


def count_color(image, color):
    """The number of pixels of this color. A mask for each channel: a loop in Python takes 0.5 s a picture."""
    from PIL import ImageChops
    red, green, blue = (channel.point([255 * (value == want) for value in range(256)])
                        for channel, want in zip(image.split(), color))
    return ImageChops.darker(ImageChops.darker(red, green), blue).histogram()[255]


class DesktopSession:
    def __init__(self, config='', directory=None, input_first=True):
        self.temporary = tempfile.TemporaryDirectory(prefix='shale-repair-') if directory is None else None
        self.path = Path(self.temporary.name if self.temporary else directory)
        self.path.mkdir(parents=True, exist_ok=True)
        self.path.chmod(0o700)
        root = Path(__file__).resolve().parents[2]
        self.env = headless_env(self.path, XDG_CACHE_HOME=str(self.path/'cache'),
                                XDG_DATA_HOME=str(self.path/'data'), XDG_STATE_HOME=str(self.path/'state'),
                                WLR_HEADLESS_OUTPUTS='3')
        self.env.pop('SHALE_SESSION', None)
        self.env['SHALE_BIN'] = self.env.get('SHALE_BIN', str(root/'build/src/shale'))
        self.env['SHALEC_BIN'] = self.env.get('SHALEC_BIN', str(root/'build/shalec/shalec'))
        self.env['INPUT_DRIVER_BIN'] = self.env.get('INPUT_DRIVER_BIN', str(root/'build/test/wayland_input_driver'))
        self.input_first = input_first  # False: the test calls start_input() itself
        self.processes = []
        self.streams = []
        write_config(self.env, config)

    def start(self, args, label, pipe=False, extra=None):
        path = self.path/(label+'.log')
        stream = path.open('w')
        self.streams.append(stream)
        p = subprocess.Popen(args, env=self.env | (extra or {}), text=True,
                             stdin=subprocess.PIPE if pipe else subprocess.DEVNULL,
                             stdout=subprocess.PIPE if pipe else stream, stderr=stream)
        self.processes.append(p)
        return p, path

    def wait(self, condition, timeout=15):
        def ready():
            assert self.compositor.poll() is None, 'compositor exited'
            return condition()

        wait_until(ready, timeout)  # __exit__ prints the logs on failure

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
        self.wait(lambda: (self.path/'shale-stream').exists() and re.search(r'xwayland: DISPLAY=(:\d+)', log.read_text()))
        self.env['DISPLAY'] = re.search(r'xwayland: DISPLAY=(:\d+)', log.read_text())[1]
        wait_answer(self.env)
        if self.input_first:
            self.start_input()
        return self

    def start_input(self):
        """Start the virtual pointer and keyboard driver; the X11 contracts start it after their client."""
        self.driver, _ = self.start([self.env['INPUT_DRIVER_BIN']], 'input', pipe=True)
        assert select.select([self.driver.stdout], [], [], HANG)[0]
        assert self.driver.stdout.readline().strip()=='ready'

    def input(self, command, settle=.07):
        self.driver.stdin.write(command+'\n')
        self.driver.stdin.flush()
        assert select.select([self.driver.stdout], [], [], HANG)[0]
        assert self.driver.stdout.readline().strip()=='done '+command
        time.sleep(settle)  # injected input has no completion signal; 0 when the caller waits on a result

    def ipc(self, *args, extra=None):
        return subprocess.check_output([self.env['SHALEC_BIN'], *map(str, args)], env=self.env | (extra or {}), text=True)

    def state(self):
        return read_state(self.env)

    def root(self, window):
        """What `query -T` has of a window, which is more than the stream."""
        return json.loads(self.ipc('query', '-T', '-n', window))['root']

    def capture(self, name):
        """The whole desktop as a Pillow RGB image; the frame is kept as name.ppm."""
        # Imported here so tests that only use wait_until need no Pillow; capture users check for it.
        from PIL import Image
        width, height, pixels = capture(self.env, path=self.path/(name+'.ppm'))
        return Image.frombytes('RGB', (width, height), pixels)

    def __exit__(self, kind, value, traceback):
        for p in reversed(self.processes):
            p.send_signal(signal.SIGKILL if kind else signal.SIGTERM)  # Meson waits half a second, and shale can hang
        for p in reversed(self.processes):
            try:
                p.wait(timeout=4)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()
        if kind:
            for path in self.path.glob('*.log'):
                print(path.name, path.read_text(errors='replace')[-2000:])
        for stream in self.streams:
            stream.close()
        if self.temporary:
            self.temporary.cleanup()
