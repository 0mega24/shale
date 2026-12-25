# SPDX-License-Identifier: BSD-2-Clause
"""A client of the event stream that keeps the state as a shell does."""
import json
import select
import socket

KINDS = ('monitors', 'workspaces', 'subspaces', 'windows', 'tabs', 'cards', 'thumbnails', 'devices')
SINGLES = ('focus', 'stack', 'session', 'overview', 'pick_place')


class Stream:
    def __init__(self, session, watch=True):
        self.socket = socket.socket(socket.AF_UNIX)
        self.socket.settimeout(10)
        self.socket.connect(str(session.path/'shale-stream'))
        self.buffer = b''
        hello = self.read()
        assert hello['type'] == 'hello' and hello['protocol'] == 3 and hello['version'], hello
        self.windows = None
        self.revision = 0
        self.asked = 0
        self.sent = []  # the kinds in each patch
        if watch:
            self.send(b'{"type":"watch"}\n')

    def send(self, data):
        self.socket.sendall(data)

    def close(self):
        self.socket.close()

    def read(self):
        """The next message, or None when shale has closed the connection."""
        while b'\n' not in self.buffer:
            data = self.socket.recv(1 << 16)
            if not data:
                return None
            self.buffer += data
        line, self.buffer = self.buffer.split(b'\n', 1)
        return json.loads(line.decode())  # decode() refuses invalid UTF-8

    def apply(self):
        """Reads one message and changes the state. An answer to a command changes nothing."""
        message = self.read()
        if message['type'] == 'done':
            assert self.revision <= message['revision'], (self.revision, message)
            return message
        if message['type'] == 'full':
            assert self.windows is None, 'a second full state'
            for key in (*KINDS, *SINGLES):
                setattr(self, key, message[key])
        else:
            assert message['type'] == 'patch' and message['revision'] > self.revision, message
            assert any(message.get(key, {}) != {} for key in (*KINDS, *SINGLES)), 'an empty patch'
            self.sent += message
            for kind in KINDS:
                for key, value in message.get(kind, {}).items():
                    if value is None:
                        del getattr(self, kind)[key]  # KeyError: gone, but this client never had it
                    else:
                        getattr(self, kind)[key] = value
            for key in SINGLES:
                setattr(self, key, message.get(key, getattr(self, key)))
        assert all(value['id'] == int(key) for kind in KINDS for key, value in getattr(self, kind).items())
        assert self.cards.keys() <= self.windows.keys(), f'cards {list(self.cards)} of the windows {list(self.windows)}'
        assert not self.overview or str(self.overview['selected'] or 'None') in [*self.cards, 'None'], (self.overview, self.cards)
        self.revision = message['revision']
        return message

    def do(self, *args):
        """The answer to a command. When it is here, this client has what the command changed."""
        self.asked += 1
        self.send(json.dumps({'type': 'do', 'id': self.asked, 'args': [*map(str, args)]}).encode() + b'\n')
        while (message := self.apply())['type'] != 'done':
            pass
        assert message['id'] == self.asked, (self.asked, message)
        while b'\n' in self.buffer:  # it came together with the answer, so the socket does not become readable for it
            self.apply()
        return message

    def until(self, condition):
        while self.windows is None or not condition(self.windows):
            self.apply()

    # --- the state in the words of a test
    def listed(self):
        """The windows outside the scratchpad, with their monitor and subspace as objects. Their kind is the state, or fullscreen."""
        nowhere = {'id': None, 'name': None}
        return [w | {'monitor': self.monitors.get(str(w['monitor']), nowhere), 'subspace': self.subspaces[str(w['subspace'])],
                     'kind': 'fullscreen' if w['fullscreen'] else w['state'], 'focused': w['id'] == self.focus['window']}
                for w in self.windows.values() if w['state'] != 'scratchpad']

    def names(self, monitor=None):
        """The subspaces in their order, of the monitor with this name or of all: the ones that wait come last."""
        there = [s for s in self.subspaces.values()
                 if monitor is None or s['monitor'] and self.monitors[str(s['monitor'])]['name'] == monitor]
        return [s['name'] for s in sorted(there, key=lambda s: (s['monitor'] is None, s['monitor'] or 0, s['order']))]

    def focused(self, kind):
        """The name of the 'monitor' or the 'subspace' with the focus."""
        return getattr(self, kind + 's').get(str(self.focus[kind]), {'name': None})['name']

    def catch_up(self):
        """Applies what shale has sent. An answer to a command comes after the patches of the turns before it."""
        while select.select([self.socket], [], [], 0)[0]:
            data = self.socket.recv(1 << 16)
            if not data:
                raise EOFError('shale closed the stream')
            self.buffer += data
        while b'\n' in self.buffer:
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
