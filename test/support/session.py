# SPDX-License-Identifier: BSD-2-Clause
"""One headless shale for a test, with its clients. A test never sleeps: `wait` looks again after each
event of shale and each line of a client, and HANG is the only limit on time. `until` is for what nobody tells."""
import json
import os
import selectors
import signal
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from stream import Stream

HANG = 30  # seconds without the answer: shale or a client hangs. No result depends on it.
LOG_TAIL = 60
# Meson ends a test with SIGTERM: leave through __exit__, which stops the programs.
signal.signal(signal.SIGTERM, lambda *_: sys.exit('ended by SIGTERM'))


class Failed(Exception):
    """shale answered a command with an error."""


def own_processes():
    """The name of each process of this test: only they have its mount namespace. Without isolate.sh that is every
    process of the user, and the tests stop and kill what they get here."""
    own = os.readlink('/proc/self/ns/mnt')
    if os.environ.get('SHALE_TEST_NAMESPACE') != own:
        sys.exit('not isolated: run it by make, or as test/support/isolate.sh python3 TEST')
    found = {}
    for process in Path('/proc').glob('[0-9]*'):
        try:
            if os.readlink(process/'ns/mnt') == own:
                found[int(process.name)] = (process/'comm').read_text().strip()
        except OSError:  # it ended, or belongs to another user
            pass
    return found


def write_cursor_theme(cursors, sizes, colors=(0xffff0000,) * 4, hot=lambda size: (0, 0)):
    """An Xcursor theme whose default cursor is a square of each size: its quarters, first the two at the top."""
    cursors.mkdir(parents=True)
    toc, chunks = b'', b''
    for size in sizes:
        toc += struct.pack('<3I', 0xfffd0002, size, 16 + 12 * len(sizes) + len(chunks))
        chunks += struct.pack('<9I', 36, 0xfffd0002, size, 1, size, size, *hot(size), 0)
        for left, right in colors[:2], colors[2:]:
            chunks += (struct.pack('<I', left) * (size // 2) + struct.pack('<I', right) * (size // 2)) * (size // 2)
    (cursors/'default').write_bytes(struct.pack('<4s3I', b'Xcur', 16, 0x10000, len(sizes)) + toc + chunks)


def pixel(frame, x, y):
    """The (r, g, b) of one pixel of a picture of Session.capture."""
    width, _, pixels = frame
    offset = (y * width + x) * 3
    return tuple(pixels[offset:offset + 3])


def pixels_of(frame, color):
    """How many pixels have this color, RRGGBB."""
    reds, greens, blues = (int.from_bytes(frame[2][i::3].translate(bytes(value == want for value in range(256))))
                           for i, want in enumerate(bytes.fromhex(color)))
    return (reds & greens & blues).bit_count()


def changed(before, after):
    """The box of the pixels that differ."""
    width, height, _ = before
    rows = [(y, a, b) for y in range(height)
            if (a := before[2][y*width*3:(y + 1)*width*3]) != (b := after[2][y*width*3:(y + 1)*width*3])]
    columns = {i // 3 for _, a, b in rows for i in range(width*3) if a[i] != b[i]}
    return (min(columns), rows[0][0], len(columns), len(rows)) if rows else (0, 0, 0, 0)


def share(rows):
    """The rows for this process. Meson cuts a long table into `parts`; by hand it is all of it."""
    part, parts = map(int, os.environ.get('PART', '0/1').split('/'))
    rows = list(rows)
    return rows[len(rows) * part // parts:len(rows) * (part + 1) // parts]


class Client:
    """A program of test/clients: `client('open', 'a')` returns when shale has handled the command."""

    def __init__(self, session, program, process=None):
        self.session = session
        self.program = program
        self.events = []
        self.buffer = b''
        self.process = process or subprocess.Popen([os.environ[program]], env=session.env, stdin=subprocess.PIPE,
                                                   stdout=subprocess.PIPE)
        os.set_blocking(self.process.stdout.fileno(), False)
        session.watch(self.process.stdout, self.read)
        self.answer('the start')

    def read(self):
        data = self.process.stdout.read()
        if data == b'':
            self.session.unwatch(self.process.stdout)
        self.buffer += data or b''
        *lines, self.buffer = self.buffer.split(b'\n')
        self.events += [line.decode() for line in lines]

    def take(self, event):
        """Removes the event when it is there."""
        if event in self.events:
            self.events.remove(event)
            return True
        return False

    def answer(self, command):
        def answered():
            assert self.process.poll() is None or 'ok' in self.events, f'the client ended at {command}'
            return self.take('ok')
        self.session.wait(answered, f'the client to answer {command}')

    def __call__(self, *words):
        self.process.stdin.write((' '.join(words) + '\n').encode())
        self.process.stdin.flush()
        self.answer(' '.join(words))

    def kill(self):
        self.process.kill()
        self.process.wait()
        self.session.unwatch(self.process.stdout)


class Keyboard:
    """A virtual keyboard. Each call returns when shale has handled it."""

    def __init__(self, session):
        self.process = subprocess.Popen([os.environ['INPUT_DRIVER_BIN']], env=session.env, stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, text=True)
        assert self.process.stdout.readline() == 'ready\n'

    def __call__(self, *commands):
        for command in commands:
            print(command, file=self.process.stdin, flush=True)
            assert self.process.stdout.readline() == f'done {command}\n'

    def tap(self, key, modifiers=0):
        self(f'modifiers {modifiers}', f'key {key} 1', f'key {key} 0', 'modifiers 0')

    def close(self):
        self.process.stdin.close()
        self.process.wait()


class Session:
    def __init__(self, config='', args=(), **env):
        self.args = args
        self.directory = tempfile.TemporaryDirectory(prefix='shale-')
        self.path = Path(self.directory.name)
        # XCURSOR_PATH: only a theme of the test. The pointer is in the pictures, and the shadow of a theme of the machine changes them.
        self.env = {**os.environ, 'XDG_RUNTIME_DIR': str(self.path), 'XDG_CONFIG_HOME': str(self.path/'config'),
                    'XDG_CACHE_HOME': str(self.path/'cache'), 'XDG_DATA_HOME': str(self.path/'data'),
                    'XCURSOR_PATH': str(self.path/'data/icons'),
                    'XDG_STATE_HOME': str(self.path/'state'), 'WAYLAND_DISPLAY': 'wayland-0',
                    'WLR_BACKENDS': 'headless', 'WLR_RENDERER': 'gles2', 'WLR_LIBINPUT_NO_DEVICES': '1',
                    'SHALE_CHECK_MODEL': '1', **env}
        for name in ('DISPLAY', 'SHALE_SESSION', 'SHALE_STREAM'):
            self.env.pop(name, None)
        (self.path/'config/shale').mkdir(parents=True)
        (self.path/'config/shale/init.lua').write_text('config("animation.profile", "none")\n' + config)
        self.log = self.path/'shale.log'
        self.selector = selectors.DefaultSelector()
        self.clients = []
        self.reads = 0

    # --- waiting
    def watch(self, file, read):
        self.selector.register(file, selectors.EVENT_READ, read)

    def unwatch(self, file):
        if file in self.selector.get_map():
            self.selector.unregister(file)

    def poll(self, timeout=0):
        """Reads what has arrived."""
        for key, _ in self.selector.select(timeout):
            self.reads += 1
            key.data()

    def wait(self, condition, what):
        """Returns the first true value of condition(). what: a text, or a function that gives it."""
        end = time.monotonic() + HANG
        told, reads = True, self.reads
        while True:
            self.poll()
            told = told or self.reads != reads
            reads = self.reads
            value = condition()
            if value:
                assert told, f'{what() if callable(what) else what}: it is there, but nothing told it, so the test slept {HANG} s. Use until'
                return value
            left = end - time.monotonic()
            assert left > 0, f'hang: waited {HANG} s for {what() if callable(what) else what}'
            assert self.server.poll() is None, f'shale ended with status {self.server.returncode}'
            if self.reads == reads:  # else a command in the condition has read an event, which can make it true
                self.poll(left)
                told = self.reads != reads

    def settle(self):
        time.sleep(.05)

    def until(self, condition, what):
        """Asks again until it is true, for what no event tells: a file, a log, a picture."""
        end = time.monotonic() + HANG
        while not condition():
            assert time.monotonic() < end, f'hang: waited {HANG} s for {what() if callable(what) else what}'
            self.settle()

    # --- shale
    def command(self, *args):
        """Sends one command as shalec does, on its own connection, and returns the answer."""
        stream = Stream(self, watch=False)
        try:
            return stream.do(*map(str, args))
        finally:
            stream.close()

    def ipc(self, *args):
        """The answer to a command, as shalec prints it."""
        self.poll()  # after a command a test knows what came before it
        done = self.command(*args)
        if not done['ok']:
            raise Failed(f"{' '.join(map(str, args))}: {done['error']}")
        return done['output']

    def refused(self, *args):
        """Why shale refuses the command."""
        done = self.command(*args)
        assert not done['ok'], (args, done)
        return done['error']

    def query(self, *args):
        return json.loads(self.ipc('query', *args))

    def root(self, window):
        """What `query -T` has of a window, which is more than the stream: its effects, and the size that it drew."""
        return self.query('-T', '-n', window)['root']

    def capture(self, monitor=None):
        """One picture of a monitor or of all of them, as (width, height, RGB bytes)."""
        data = subprocess.run(['grim', '-t', 'ppm', *(['-o', monitor] if monitor else []), '-'], env=self.env,
                              check=True, capture_output=True, timeout=HANG).stdout
        magic, size, maximum, pixels = data.split(b'\n', 3)  # split() alone would also eat pixels that are white space
        width, height = map(int, size.split())
        assert (magic, maximum, len(pixels)) == (b'P6', b'255', width * height * 3), data[:32]
        return width, height, pixels

    def config_errors(self):
        """What is wrong in init.lua: the first 32."""
        config = self.state().session['config']
        assert len(config['errors']) == min(config['error_count'], 32), config
        return config['errors']

    def signal(self, number):
        """Sends a signal and returns when shale has handled it."""
        self.server.send_signal(number)
        for _ in range(2):  # shale can read the first command before the signal, not the second
            self.ipc('query', '-T')

    def state(self):
        """The stream with all that shale did so far."""
        revision = self.stream.revision
        self.stream.do('query', '-T')
        self.reads += self.stream.revision != revision  # wait() must look again, not sleep for a patch that came here
        return self.stream

    def read_events(self):
        try:
            self.stream.catch_up()
        except EOFError:
            self.unwatch(self.events)

    def leave_stream(self):
        """For a test of a stream without a client. After it, `wait` looks again only when a client says something."""
        self.unwatch(self.events)
        self.events.close()
        for _ in range(2):  # as in signal()
            self.ipc('query', '-T')

    def client(self, program='WAYLAND_CLIENT_BIN', process=None):
        client = Client(self, program, process)
        self.clients.append(client)
        return client

    def x11_display(self):
        """The display of Xwayland; X11 clients of this session use it."""
        for line in self.log.read_text(errors='replace').splitlines():
            if 'xwayland: DISPLAY=' in line:
                self.env['DISPLAY'] = line.split('DISPLAY=')[1].split()[0]
        return self.env['DISPLAY']

    def __enter__(self):
        with self.log.open('w') as log:
            self.server = subprocess.Popen([os.environ['SHALE_BIN'], *self.args], env=self.env, stdin=subprocess.DEVNULL,
                                           stdout=log, stderr=subprocess.STDOUT)
        try:
            end = time.monotonic() + HANG
            self.stream = None
            while not self.stream:  # nothing tells that it is there
                assert self.server.poll() is None and time.monotonic() < end, 'shale does not start'
                try:
                    self.stream = Stream(self)
                except (FileNotFoundError, ConnectionRefusedError):
                    time.sleep(.005)
            self.stream.apply()
            self.events = self.stream.socket  # each change wakes `wait`
            self.watch(self.events, self.read_events)
        except BaseException:
            self.__exit__(*sys.exc_info())
            raise
        return self

    def __exit__(self, kind, value, traceback):
        try:
            if kind is None:
                self.ipc('wm', '-q')
                status = self.server.wait(HANG)
                assert status == 0, f'shale ended with status {status}'
        except BaseException:
            kind = True
            raise
        finally:
            for process in [client.process for client in self.clients] + [self.server]:
                if process.poll() is None:
                    process.send_signal(signal.SIGKILL)
                process.wait()
            if kind is not None:
                print(f'--- the end of the shale log\n{self.tail()}', file=sys.stderr)
            self.selector.close()
            self.directory.cleanup()

    def tail(self):
        return '\n'.join(self.log.read_text(errors='replace').splitlines()[-LOG_TAIL:])
