#!/usr/bin/env python3
"""The event stream: hello, watch, full and patch, broken clients, and a client that stops reading."""
import json
import os
from pathlib import Path
import socket
import stat
import struct
from desktop_session import DesktopSession

CLIENT = os.environ['HEADLESS_CLIENT_BIN']
LIMIT = 64 * 1024


class Stream:
    def __init__(self, session, watch=True):
        self.socket = socket.socket(socket.AF_UNIX)
        self.socket.settimeout(10)
        self.socket.connect(str(session.path/'shale-stream'))
        self.lines = self.socket.makefile('rb')
        hello = self.read()
        assert hello['type'] == 'hello' and hello['protocol'] == 1 and hello['version'], hello
        self.windows = None
        if watch:
            self.send(b'{"type":"watch"}\n')

    def send(self, data):
        self.socket.sendall(data)

    def close(self):
        self.lines.close()  # it keeps the connection open too
        self.socket.close()

    def read(self):
        line = self.lines.readline()
        return json.loads(line.decode()) if line else None  # decode() refuses invalid UTF-8

    def apply(self):
        """Reads one message and changes the state as a shell does."""
        message = self.read()
        if message['type'] == 'full':
            assert self.windows is None, 'a second full state'
            self.windows = message['windows']
        else:
            assert message['type'] == 'patch' and message['revision'] > self.revision, message
            assert message['windows'], 'an empty patch'
            for key, value in message['windows'].items():
                if value is None:
                    del self.windows[key]  # KeyError: gone, but this client never had it
                else:
                    self.windows[key] = value
        assert all(value['id'] == int(key) for key, value in self.windows.items())
        self.revision = message['revision']
        return message

    def until(self, condition):
        while self.windows is None or not condition(self.windows):
            self.apply()

    def error(self):
        """The reason why shale closes the connection, which it must do."""
        try:
            last = None
            while (message := self.read()) is not None:
                last = message
        except ConnectionResetError:
            pass
        return last['message'] if last and last['type'] == 'error' else last


def titles(windows):
    return sorted(window['title'] for window in windows.values())


def command(session, *args):
    """shalec without a new process: a stuck reader needs thousands of changes."""
    payload = b'\0'.join(arg.encode() for arg in args) + b'\0'
    with socket.socket(socket.AF_UNIX) as s:
        s.connect(str(session.path/'shale-socket'))
        s.sendall(struct.pack('<I', len(payload)) + payload)
        assert s.recv(1) == b'\0', args


def memory(session):
    """What only this shale holds, in KiB."""
    rollup = Path(f'/proc/{session.compositor.pid}/smaps_rollup').read_text()
    return int(rollup.split('Private_Dirty:')[1].split()[0])


def check_state(session):
    first, _ = session.start([CLIENT], 'one', extra={'SHALE_HEADLESS_TITLE': 'one', 'SHALE_HEADLESS_APP_ID': 'app'})
    session.wait(lambda: '"one"' in session.ipc('query', '--windows'))
    stream = Stream(session)
    assert stream.apply()['type'] == 'full'
    (window,) = stream.windows.values()
    assert window == {'id': window['id'], 'title': 'one', 'app_id': 'app'}, window
    # A title of X11 can have any bytes: a lone one, a cut character, a surrogate, a too long form.
    bad = b'a\xff b\xe2\x82 c\xed\xa0\x80 d\xc0\xaf \xf0\x9f\x98\x80'
    valid = 'a\ufffd b\ufffd\ufffd c\ufffd\ufffd\ufffd d\ufffd\ufffd \U0001f600'
    session.start([os.environ['X11_CLIENT_BIN'], 'name', bad, 'map', 'sleep', '60000'], 'bad')
    stream.until(lambda windows: valid in titles(windows))
    # The id stays when the window goes to the scratchpad and back, and is not used again.
    node = next(w['id'] for w in json.loads(session.ipc('query', '--windows')) if w['title'] == 'one')
    session.ipc('node', node, '-f')
    session.ipc('scratchpad', 'demote')
    session.ipc('scratchpad', 'toggle', 'last')
    session.ipc('scratchpad', 'promote', 'last')
    again = next(w['id'] for w in json.loads(session.ipc('query', '--windows')) if w['title'] == 'one')
    assert again != node  # a node id changes, so the wait below cannot pass on the old state
    stream.apply()
    assert stream.windows[str(window['id'])] == window
    first.terminate()
    stream.until(lambda windows: 'one' not in titles(windows))
    assert str(window['id']) not in stream.windows
    session.start([CLIENT], 'two', extra={'SHALE_HEADLESS_TITLE': 'two'})
    stream.until(lambda windows: 'two' in titles(windows))
    assert next(w['id'] for w in stream.windows.values() if w['title'] == 'two') > max(
        w['id'] for w in stream.windows.values() if w['title'] != 'two')
    late = Stream(session)
    late.apply()
    assert late.windows == stream.windows and late.revision == stream.revision
    late.send(b'{"type":"a word of a later version"}\n')
    session.start([CLIENT], 'three', extra={'SHALE_HEADLESS_TITLE': 'three'})
    late.until(lambda windows: 'three' in titles(windows))


def check_broken(session):
    for data, reason in (
            (b'nonsense\n', 'not a JSON object'),
            (b'[]\n', 'not a JSON object'),
            (b'{"type":"other"}\n', 'the first message must be watch'),
            (b'{"type":"watch"}\n{"type":\n', 'not a JSON object'),
            (b' ' * LIMIT, 'a line is longer than 65535 bytes')):
        stream = Stream(session, watch=False)
        stream.send(data)
        assert stream.error() == reason, (data[:40], reason)
        stream.close()
    longest = Stream(session, watch=False)
    longest.send(b'{"type":')
    longest.send(b'"watch"}'.rjust(LIMIT - 9) + b'\n')
    assert longest.apply()['type'] == 'full'
    longest.close()
    # Connections that say nothing, or stop in a line, have a limit too. It is free again after them.
    silent = []
    def full():
        silent.append(Stream(session, watch=False))
        silent[-1].send(b'{"ty')
    for _ in range(70):
        try:
            full()
        except (AssertionError, ConnectionError, BrokenPipeError):
            break
    assert 50 < len(silent) < 70, len(silent)
    for stream in silent:
        stream.close()
    assert Stream(session).apply()['type'] == 'full'


def check_stuck(session, changes):
    """A client that stops reading costs one message, not one for each change."""
    session.start([CLIENT], 'long', extra={'SHALE_HEADLESS_TITLE': 'x' * 2000})
    reader = Stream(session)
    reader.until(lambda windows: any(len(window['title']) == 2000 for window in windows.values()))
    stuck = Stream(session)
    stuck.apply()
    node = next(w['id'] for w in json.loads(session.ipc('query', '--windows')) if len(w['title']) == 2000)
    def change(count):
        for i in range(count):
            command(session, 'node', node, '-g', 'marked=' + ('on' if i % 2 == 0 else 'off'))
            reader.apply()
    change(400)  # fills the socket buffer
    before = memory(session)
    change(changes)
    after = memory(session)
    print(f'{changes} changes of 2 kB with a stuck client: {before} -> {after} KiB')
    # The sanitizer build keeps freed memory back; there the one big step below is the proof.
    assert after - before < 1024 or 'ASAN_OPTIONS' in os.environ, (before, after)
    late, _ = session.start([CLIENT], 'late', extra={'SHALE_HEADLESS_TITLE': 'late'})
    reader.until(lambda windows: 'late' in titles(windows))
    steps = []
    while stuck.revision < reader.revision:
        was = stuck.revision
        stuck.apply()
        steps.append(stuck.revision - was)
    assert stuck.windows == reader.windows
    # What was in the socket comes first, one by one. Then one patch has all the rest.
    assert max(steps) > changes / 2 and steps.index(max(steps)) >= len(steps) - 3, steps[-5:]
    print(f'then {len(steps)} messages, the biggest step is {max(steps)} revisions')


def check_socket(session):
    for name in ('shale-stream', 'shale-socket'):
        mode = (session.path/name).stat().st_mode
        assert stat.S_ISSOCK(mode) and stat.S_IMODE(mode) == 0o600, (name, oct(mode))
    # A second shale in the same runtime folder takes its own name and leaves the first alone.
    second, _ = session.start([session.env['SHALE_BIN'], '-s', 'echo "$SHALE_STREAM" > "$XDG_RUNTIME_DIR/second"'], 'second')
    own = session.path/f'shale-stream-{second.pid}'
    session.wait(lambda: (session.path/'second').exists() and (session.path/'second').read_text())
    assert (session.path/'second').read_text().strip() == str(own)
    second.terminate()
    second.wait(10)
    assert not own.exists() and Stream(session).apply()['type'] == 'full'
    assert not list(session.path.glob('shale-stream*.tmp'))


if __name__ == '__main__':
    session = DesktopSession('config("animation.profile", "none")\n', input_first=False)
    stale = socket.socket(socket.AF_UNIX)  # as a crash leaves it: a file, and nobody listens
    stale.bind(str(session.path/'shale-stream'))
    stale.close()
    with session:
        check_socket(session)
        check_state(session)
        check_broken(session)
        check_stuck(session, int(os.environ.get('STREAM_CHANGES', 3000)))
        session.compositor.terminate()
        assert session.compositor.wait(10) == 0
        assert not (session.path/'shale-stream').exists()
    print('PASS: stream')
