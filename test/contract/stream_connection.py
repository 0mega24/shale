#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The event stream: hello, watch, full and patch, broken clients, and a client that stops reading."""
import os
from pathlib import Path
import resource
import signal
import socket
import stat
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Session  # noqa: E402
from stream import KINDS, SINGLES, Stream  # noqa: E402

LIMIT = 64 * 1024


def start(session, name, *args, **env):
    """Another program with its own log."""
    log = session.path/f'{name}.log'
    with log.open('w') as output:
        process = subprocess.Popen(args, env=session.env | env, stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT)
    return process, log


def titled(session, title):
    client = session.client()
    client('open', 'app')
    client('title', 'app', title)
    return client


def titles(windows):
    return sorted(window['title'] for window in windows.values())


def memory(session):
    """What only this shale holds, in KiB."""
    rollup = Path(f'/proc/{session.server.pid}/smaps_rollup').read_text()
    return int(rollup.split('Private_Dirty:')[1].split()[0])


def check_state(session):
    first = titled(session, 'one')
    stream = Stream(session)
    assert stream.apply()['type'] == 'full'
    (window,) = stream.windows.values()
    assert (window['title'], window['app_id']) == ('one', 'app'), window
    # A title of X11 can have any bytes: a lone one, a cut character, a surrogate, a too long form.
    bad = b'a\xff b\xe2\x82 c\xed\xa0\x80 d\xc0\xaf \xf0\x9f\x98\x80'
    valid = 'a\ufffd b\ufffd c\ufffd\ufffd\ufffd d\ufffd\ufffd \U0001f600'
    session.x11_display()
    x11, _ = start(session, 'bad', os.environ['X11_CLIENT_BIN'], 'name', bad, 'map', 'sleep', '60000')
    stream.until(lambda windows: valid in titles(windows))
    # The id stays when the window goes to the scratchpad and back, and is not used again.
    node = next(w['id'] for w in session.state().listed() if w['title'] == 'one')
    session.ipc('node', node, '-f')
    session.ipc('scratchpad', 'move')
    session.ipc('scratchpad', 'toggle', 'last')
    session.ipc('scratchpad', 'move')
    again = next(w['id'] for w in session.state().listed() if w['title'] == 'one')
    assert again == node == window['id'], 'the scratchpad gives a window another id'
    stream.catch_up()
    now = stream.windows[str(window['id'])]
    assert (now['title'], now['state']) == ('one', 'tiled'), now
    first.kill()
    stream.until(lambda windows: 'one' not in titles(windows))
    assert str(window['id']) not in stream.windows
    titled(session, 'two')
    stream.until(lambda windows: 'two' in titles(windows))
    assert next(w['id'] for w in stream.windows.values() if w['title'] == 'two') > max(
        w['id'] for w in stream.windows.values() if w['title'] != 'two')
    late = Stream(session)
    late.apply()
    stream.catch_up()
    assert all(getattr(late, key) == getattr(stream, key) for key in (*KINDS, *SINGLES, 'revision'))
    late.send(b'{"type":"a word of a later version"}\n')
    titled(session, 'three')
    late.until(lambda windows: 'three' in titles(windows))
    x11.kill()
    x11.wait()


def check_broken(session):
    for data, reason in (
            (b'nonsense\n', 'not a JSON object'),
            (b'[]\n', 'not a JSON object'),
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
    # 64 can watch, of the 256 that can connect, and shale serves them all the time. The session is one that watches.
    others = [Stream(session, watch=False) for _ in range(256 - 65)]
    for number, stream in enumerate(others):
        stream.send((b'{"ty', b'{"type":"do","args":["query","-T"]}\n', b'')[number % 3])
    watching = [Stream(session) for _ in range(64 - 1)]
    assert all(stream.apply()['type'] == 'full' for stream in watching)
    last = Stream(session)
    assert last.error() == 'too many clients'
    last.close()
    session.ipc('query', '-T')
    last = Stream(session, watch=False)
    assert Stream(session, watch=False).error() == 'too many clients'
    others.append(last)
    # They leave: in a line, with an answer that they did not read, and one makes room for the next.
    for stream in others:
        stream.close()
    watching.pop().close()
    watching[0].do('query', '-T')  # shale has seen them leave
    assert Stream(session).apply()['type'] == 'full'


def check_no_descriptors(session):
    """Without a free descriptor shale does not take a client, waits without work, and takes it when it has one."""
    pid = session.server.pid
    limit = resource.prlimit(pid, resource.RLIMIT_NOFILE)
    used = {int(fd.name) for fd in Path(f'/proc/{pid}/fd').iterdir()}
    resource.prlimit(pid, resource.RLIMIT_NOFILE, (min({*range(len(used) + 1)} - used), limit[1]))

    def ticks():
        return sum(map(int, Path(f'/proc/{pid}/stat').read_text().rsplit(')', 1)[1].split()[11:13]))
    waits = socket.socket(socket.AF_UNIX)
    waits.settimeout(10)
    waits.connect(str(session.path/'shale-stream'))
    before = ticks()
    time.sleep(.5)
    spent = (ticks() - before) / os.sysconf('SC_CLK_TCK')
    resource.prlimit(pid, resource.RLIMIT_NOFILE, limit)
    assert spent < .25, f'shale worked {spent} s of 0.5 s'
    assert b'hello' in waits.recv(4096)
    waits.close()


def check_stuck(session, changes):
    """A client that stops reading costs one message, not one for each change."""
    titled(session, 'x' * 2000)
    reader = Stream(session)
    reader.until(lambda windows: any(len(window['title']) == 2000 for window in windows.values()))
    stuck = Stream(session)
    stuck.apply()
    node = next(w['id'] for w in session.state().listed() if len(w['title']) == 2000)
    commands = Stream(session, watch=False)
    def change(count):
        for i in range(count):
            assert commands.do('node', node, '-g', 'marked=' + ('on' if i % 2 == 0 else 'off'))['ok']
            reader.apply()
    change(400)  # fills the socket buffer
    before = memory(session)
    change(changes)
    after = memory(session)
    print(f'{changes} changes of 2 kB with a stuck client: {before} -> {after} KiB')
    # The sanitizer build keeps freed memory back; there the one big step below is the proof.
    assert after - before < 1024 or 'ASAN_OPTIONS' in os.environ, (before, after)
    titled(session, 'late')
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
    first = (session.path/'shale-stream').stat()
    assert stat.S_ISSOCK(first.st_mode) and stat.S_IMODE(first.st_mode) == 0o600, oct(first.st_mode)
    # A second shale in the same runtime folder takes its own name and leaves the first alone. The path is there only
    # when it listens, and this one is slow to do so.
    says = session.path/'second'
    second, log = start(session, 'second', os.environ['SHALE_BIN'], '-s', f'echo "$SHALE_STREAM$LD_PRELOAD" > {says}', LD_PRELOAD=os.environ['SLOW_LISTEN_SO'])
    own = session.path/f'shale-stream-{second.pid}'
    end = time.monotonic() + HANG
    while not own.exists() or not says.exists() or not says.read_text():  # nothing tells that they are there
        assert second.poll() is None and time.monotonic() < end, log.read_text()[-2000:]
        time.sleep(.01)
    assert says.read_text().strip() == str(own)
    subprocess.run([os.environ['SHALEC_BIN'], 'query', '-T'], env=session.env | {'SHALE_STREAM': str(own)}, stdout=subprocess.DEVNULL, check=True)
    second.terminate()  # as at a logout; `wm -q` ends the first one
    assert second.wait(HANG) == 0 and not own.exists()
    assert (session.path/'shale-stream').stat().st_ino == first.st_ino and Stream(session).apply()['type'] == 'full'
    assert not list(session.path.glob('shale-stream*.tmp'))


def check_hung(session):
    """A shale that hangs, with all of its queue taken, does not keep the next one from its start."""
    session.server.send_signal(signal.SIGSTOP)
    queue = []
    while True:
        queue.append(socket.socket(socket.AF_UNIX))
        queue[-1].setblocking(False)
        if queue[-1].connect_ex(str(session.path/'shale-stream')) != 0:
            break
    second, log = start(session, 'after', os.environ['SHALE_BIN'])
    end = time.monotonic() + HANG
    while not (session.path/f'shale-stream-{second.pid}').exists():
        assert second.poll() is None and time.monotonic() < end, log.read_text()[-2000:]
        time.sleep(.01)
    second.terminate()
    assert second.wait(HANG) == 0
    for client in queue:
        client.close()
    session.server.send_signal(signal.SIGCONT)


def check_log_file(session):
    """A program that shale starts does not hold the log open."""
    log, files = session.path/'own.log', session.path/'files'
    second, _ = start(session, 'logs', os.environ['SHALE_BIN'], '-l', str(log), '-s', f'readlink /proc/$$/fd/* >{files}.new; mv {files}.new {files}')
    end = time.monotonic() + HANG
    while not files.exists():
        assert second.poll() is None and time.monotonic() < end, log.read_text()[-2000:]
        time.sleep(.01)
    assert log.read_text() and str(log) not in files.read_text(), files.read_text()
    second.terminate()
    assert second.wait(HANG) == 0


def check_start_errors(session):
    """A start that fails says why and ends with 1."""
    (session.path/'used/shale-stream.tmp/used').mkdir(parents=True)
    starts = [('failed to add a Wayland socket', {'XDG_RUNTIME_DIR': str(session.path/'missing')}),
              ('failed to start the event stream', {'XDG_RUNTIME_DIR': str(session.path/'used')})]
    if not os.environ['BUNDLED']:
        starts.append(('failed to start the backend', {'LD_PRELOAD': os.environ['FAIL_BACKEND_START_SO']}))
    started = [(text, *start(session, text.replace(' ', '-'), os.environ['SHALE_BIN'], **env)) for text, env in starts]
    for text, process, log in started:
        assert process.wait(20) == 1 and text in log.read_text(), (text, process.returncode, log.read_text()[-2000:])


if __name__ == '__main__':
    session = Session()
    stale = socket.socket(socket.AF_UNIX)  # as a crash leaves it: a file, and nobody listens
    stale.bind(str(session.path/'shale-stream'))
    stale.close()
    with session:
        check_socket(session)
        check_hung(session)
        check_log_file(session)
        check_start_errors(session)
        check_state(session)
        check_broken(session)
        check_no_descriptors(session)
        check_stuck(session, int(os.environ.get('STREAM_CHANGES', 3000)))
