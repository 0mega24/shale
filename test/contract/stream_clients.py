#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Random clients of the event stream: they come and go, read a few bytes at a time, send commands and read
nothing, stop in a line or send nonsense. Those that stay end with the state of a new client and with one answer
for each command, in order. Shale ends with no more sockets than it had, and on the sanitizer build with no
memory that the stream or a command forgot to free.

stream_clients.py SEED [STEPS]"""
import json
import os
import random
import re
import sys
import time
from contextlib import suppress
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Session  # noqa: E402
from stream import KINDS, SINGLES, Stream  # noqa: E402

SEED = int(os.environ.get('RANDOM_SEED') or sys.argv[1])
STEPS = int(sys.argv[2]) if len(sys.argv) > 2 else 1500
MAX_CLIENTS = 40  # below the cap of 64
BROKEN = (b'nonsense\n', b'[]\n', b'{"type":\n', b'\0\n', b'\xff\xfe\n', b' ' * 65536)


class Watcher(Stream):
    """Reads and writes only when it is told to."""

    def __init__(self, session):
        super().__init__(session, watch=False)
        self.unsent = b'{"type":"watch"}\n'
        self.answered = 0

    def write(self, limit=1 << 20):
        """What the socket takes, which can end inside a line."""
        self.socket.setblocking(False)
        try:
            while self.unsent and limit > 0:
                sent = self.socket.send(self.unsent[:limit])
                self.unsent = self.unsent[sent:]
                limit -= sent
        except BlockingIOError:
            pass
        self.socket.settimeout(10)

    def ask(self, *args):
        self.asked += 1
        self.unsent += json.dumps({'type': 'do', 'id': self.asked, 'args': args}).encode() + b'\n'

    def take(self, limit=1 << 20):
        """Reads up to so many bytes, and applies the lines that are complete."""
        self.socket.setblocking(False)
        try:
            while limit > 0:
                data = self.socket.recv(min(limit, 1 << 16))
                assert data, 'shale closed a good client'
                self.buffer += data
                limit -= len(data)
        except BlockingIOError:
            pass
        self.socket.settimeout(10)
        while b'\n' in self.buffer:
            message = self.apply()
            if message['type'] == 'done':
                self.answered += 1
                assert message['id'] == self.answered, (self.answered, message)


class Walk:
    def __init__(self, session, rng):
        self.session = session
        self.rng = rng
        self.app = session.client()
        self.watchers = []
        self.others = []  # connections that never watch
        self.names = []
        self.opened = 0

    def connect(self):
        if len(self.watchers) + len(self.others) < MAX_CLIENTS:
            self.watchers.append(Watcher(self.session))

    def connect_silent(self):
        if len(self.watchers) + len(self.others) < MAX_CLIENTS:
            stream = Stream(self.session, watch=False)
            stream.send(self.rng.choice([b'', b'{"ty', b' ' * 60000]))
            self.others.append(stream)

    def drop(self):
        """Without a goodbye, also with unread messages or a command that waits."""
        clients = self.rng.choice([self.watchers, self.others])
        if clients:
            clients.pop(self.rng.randrange(len(clients))).close()

    def breaks(self):
        stream = Stream(self.session, watch=self.rng.random() < 0.5)
        stream.send(self.rng.choice(BROKEN))
        stream.error()
        stream.close()

    def read(self):
        for watcher in self.watchers:
            if self.rng.random() < 0.3:
                watcher.take(self.rng.choice([1, 100, 3000, 1 << 20]))

    def write(self):
        for watcher in self.watchers:
            if self.rng.random() < 0.5:
                watcher.write(self.rng.choice([5, 60, 1 << 20]))

    def ask(self):
        """Commands of a client, some of which fail."""
        if self.watchers:
            watcher = self.rng.choice(self.watchers)
            for _ in range(self.rng.choice([1, 3, 100])):
                window = str(self.rng.randint(1, self.opened + 1))
                watcher.ask(*self.rng.choice([
                    ('node', window, '-g', 'marked'), ('node', window, '-f'), ('subspace', self.rng.choice(['one', 'two']), '-f'),
                    ('query', '-T'), ('nonsense',)]))

    def window(self):
        if len(self.names) < 5 and self.rng.random() < 0.6:
            self.opened += 1
            self.names.append(f'window-{self.opened}')
            self.app('open', self.names[-1])
        elif self.names:
            self.app('close', self.names.pop(self.rng.randrange(len(self.names))))

    def settle(self):
        """Everything is read and answered: all have the same state."""
        def done():
            for watcher in self.watchers:
                watcher.write()
                watcher.take()
            return all(not w.unsent and w.answered == w.asked for w in self.watchers)
        for watcher in self.watchers:
            self.session.watch(watcher.socket, lambda: None)
        self.session.wait(done, 'the answers')
        for watcher in self.watchers:
            self.session.unwatch(watcher.socket)
        self.session.state().listed()
        fresh = Stream(self.session)
        fresh.apply()
        for watcher in self.watchers:
            watcher.take()
            for key in (*KINDS, *SINGLES):
                assert getattr(watcher, key) == getattr(fresh, key), (key, getattr(watcher, key), getattr(fresh, key))
        fresh.close()


WEIGHTS = {Walk.connect: 4, Walk.connect_silent: 2, Walk.drop: 3, Walk.breaks: 2, Walk.read: 8, Walk.write: 8,
           Walk.ask: 6, Walk.window: 4}


def sockets(session):
    count = 0
    for file in Path(f'/proc/{session.server.pid}/fd').iterdir():
        with suppress(FileNotFoundError):  # closed since
            count += os.readlink(file).startswith('socket:')
    return count


def leaks(log):
    """The lines of the sanitizer's report about our code. A driver and main() keep some memory to the end."""
    return sorted({line.split(' in ', 1)[-1] for line in log if re.search(r'/src/(events|ipc)/', line)})


def main():
    rng = random.Random(SEED)
    done = []
    folder = Path(os.environ['TMPDIR'])
    options = f"{os.environ.get('ASAN_OPTIONS', '')}:detect_leaks=1:log_path={folder}/leaks"
    with Session('workspace("one", {"any"}) workspace("two", {"any"})', ASAN_OPTIONS=options,
                 LSAN_OPTIONS='exitcode=0') as session:
        log = session.log.open(errors='replace')  # it has the stacks, log_path only the sum. It is deleted when shale ends
        walk = Walk(session, rng)
        assert session.state().names() == ['one', 'two']
        before = sockets(session)
        try:
            for _ in range(3):
                for _ in range(STEPS // 3):
                    step = rng.choices(list(WEIGHTS), WEIGHTS.values())[0]
                    done.append(step.__name__)
                    step(walk)
                walk.settle()
                for client in walk.watchers + walk.others:
                    client.close()
                walk.watchers, walk.others = [], []
                while walk.names:
                    walk.app('close', walk.names.pop())
                end = time.monotonic() + HANG
                while sockets(session) > before:  # no event tells that shale closed one
                    assert time.monotonic() < end, f'{before} sockets, not {sockets(session)}'
                    session.ipc('query', '-T')
        except BaseException:
            print(f'seed {SEED}, step {len(done)}: {done[-20:]}', file=sys.stderr)
            print(*(file.read_text() for file in folder.glob('leaks.*')), file=sys.stderr)  # why shale ended
            raise
    assert not (found := leaks(log)), found
    print(f'seed {SEED}: {len(done)} steps')


main()
