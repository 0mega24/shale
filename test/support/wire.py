# SPDX-License-Identifier: BSD-2-Clause
"""A Wayland client with no code for any protocol: it reads the XML, so a step can send each request, and each event
is a line of text.

  a.set_title hello              the request set_title of the object a; a new object gets the name in its place
  bind m wp_viewporter           a global, as m; with a number, that one of several (two monitors), and with one more its version
  window a [WIDTH HEIGHT]        a window that is shown: the objects a, a.xdg, a.top and a.buffer
  expect a.top.configure * $w    waits for the event and drops the ones before it. * is any word, $w keeps it
  none f.*                       no such event is there
  error wp_viewport 0            this protocol error, and it ends the client. Any other error is red
  pipe r w; read $r x; write $w x

Each step returns when shale has handled it."""
import array
import os
import socket
import struct
import xml.etree.ElementTree as ElementTree
from fnmatch import fnmatchcase


def protocols():
    """interface: its version, and the name and argument types of each request and event."""
    found = {}
    for file in os.environ['PROTOCOL_XML'].split(':'):
        for interface in ElementTree.parse(file).iter('interface'):
            found[interface.get('name')] = {
                'version': int(interface.get('version')),
                'ends': {request.get('name'): int(request.get('since', 1)) for request in interface.iter('request')
                         if request.get('type')}} | {
                kind: [(message.get('name'), [(arg.get('type'), arg.get('interface')) for arg in message.iter('arg')])
                       for message in interface.iter(kind)] for kind in ('request', 'event')}
    return found


PROTOCOLS = protocols()


def text(value):
    value = value.encode() + b'\0'
    return struct.pack('=I', len(value)) + value + bytes(-len(value) % 4)


class Wire:
    def __init__(self, session, path=None):
        self.session = session
        self.names, self.objects, self.last = {'display': 1}, {1: ('display', 'wl_display', 1)}, 1
        self.data, self.fds, self.events, self.globals, self.error, self.kept = b'', [], [], {}, None, {}
        self.socket = socket.socket(socket.AF_UNIX)
        self.socket.connect(str(path or session.path/session.env['WAYLAND_DISPLAY']))
        session.watch(self.socket, self.read)
        self('display.get_registry', 'registry')

    def close(self):
        """As a client that is killed: its objects stay behind."""
        if self.socket.fileno() >= 0:
            self.session.unwatch(self.socket)
            self.socket.close()

    def end(self):
        """As a client that leaves in order: it destroys each object, the last one first."""
        for name, number in reversed(self.names.copy().items()):
            _, interface, version = self.objects[number]
            for request, since in PROTOCOLS[interface]['ends'].items():
                if since <= int(version):
                    self.request(name, request)
                    break
        self.sync()
        assert not self.error, f'at the end: {self.error}'
        self.close()

    # --- requests
    def new(self, name, interface, version):
        self.last += 1
        self.names[name], self.objects[self.last] = self.last, (name, interface, version)
        return struct.pack('=I', self.last)

    def request(self, name, request, *args):
        number = self.names[name]
        _, interface, version = self.objects[number]
        requests = PROTOCOLS[interface]['request']
        opcode = [known for known, _ in requests].index(request)
        body, fds, args = b'', [], list(args)
        for kind, target in requests[opcode][1]:
            value = args.pop(0)
            if kind == 'new_id' and target is None:  # wl_registry.bind
                target, version, value = value, int(args.pop(0)), args.pop(0)
                body += text(target) + struct.pack('=I', version)
            if kind == 'new_id':
                body += self.new(value, target, version)
            elif kind == 'object':
                body += struct.pack('=I', 0 if value == 'null' else self.names[value])
            elif kind == 'string':
                body += struct.pack('=I', 0) if value == 'null' else text(value)
            elif kind == 'fd':
                fds.append(int(value))
            else:
                body += struct.pack('=I', int(float(value) * (256 if kind == 'fixed' else 1)) & 0xffffffff)
        assert not args, f'{interface}.{request}: {args} too many'
        try:
            self.socket.sendmsg([struct.pack('=II', number, len(body) + 8 << 16 | opcode) + body],
                                [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array('i', fds))] if fds else [])
        except BrokenPipeError:  # the reason is still to read
            pass
        for fd in fds:
            os.close(fd)
        if request in PROTOCOLS[interface]['ends']:
            del self.names[name]

    # --- events
    def read(self):
        try:
            data, fds, _, _ = socket.recv_fds(self.socket, 1 << 16, 28)
        except ConnectionResetError:
            data, fds = b'', []
        if not data:
            self.session.unwatch(self.socket)
            self.error = self.error or 'the connection ended'
        self.data, self.fds = self.data + data, self.fds + fds
        while len(self.data) >= 8:
            number, word = struct.unpack('=II', self.data[:8])
            if len(self.data) < word >> 16:
                break
            body, self.data = self.data[8:word >> 16], self.data[word >> 16:]
            self.event(number, word & 0xffff, body)

    def event(self, number, opcode, body):
        name, interface, version = self.objects[number]
        event, types = PROTOCOLS[interface]['event'][opcode]
        args, start = [], body
        for kind, target in types:
            if kind == 'fd':
                args.append(self.fds.pop(0))
                continue
            value, = struct.unpack('=i' if kind in ('int', 'fixed') else '=I', body[:4])
            body = body[4:]
            if kind in ('string', 'array'):
                value, body = body[:value], body[value + -value % 4:]
                value = value[:-1].decode() if kind == 'string' else ','.join(map(str, array.array('I', value)))
            elif kind == 'new_id':
                made = f'{name}.{sum(other.startswith(name + ".") for other in self.names) + 1}'
                self.names[made], self.objects[value], value = value, (made, target, version), made
            elif kind == 'object':
                value = self.objects[value][0] if value in self.objects else 'null'
            elif kind == 'fixed':
                value /= 256
            args.append(value)
        if self.names.get(name) != number:
            return  # it is destroyed, and shale did not know yet
        if event == 'global' and name == 'registry':
            self.globals.setdefault(args[1], []).append((args[0], args[2]))
        elif event == 'error' and name == 'display':
            self.error = f'{self.objects[struct.unpack("=I", start[:4])[0]][1]} {args[1]}'  # it can have no name any more
        elif event == 'ping' and interface == 'xdg_wm_base':
            self.request(name, 'pong', str(args[0]))
        elif event == 'configure' and interface in ('xdg_surface', 'zwlr_layer_surface_v1'):
            self.request(name, 'ack_configure', str(args[0]))
            self.events.append(f'{name}.{event}')
        elif name != 'display':
            self.events.append(' '.join(map(str, [f'{name}.{event}', *args])))

    # --- steps
    def __call__(self, word, *args):
        if word[0] == '$':  # an object that an event brought
            name, _, request = word.partition('.')
            word = f'{self.kept[name]}.{request}'
        if word not in ('expect', 'none'):
            args = [str(self.kept.get(arg, arg)) for arg in args]
        assert not self.error or word == 'error', f'before {word}: {self.error}'
        if '.' in word:
            self.request(*word.rsplit('.', 1), *args)
        else:
            getattr(self, {'error': 'fails', 'read': 'reads'}.get(word, word))(*args)
        self.sync()

    def sync(self):
        if not self.error:
            self.request('display', 'sync', 'sync')
            self.session.wait(lambda: self.error or any(e.startswith('sync.') for e in self.events), 'the answer to a sync')
            self.events = [e for e in self.events if not e.startswith('sync.')]

    def bind(self, name, interface, index='0', version=None):
        number, offered = self.globals[interface][int(index)]
        self('registry.bind', str(number), interface, version or str(min(offered, PROTOCOLS[interface]['version'])), name)

    def pattern(self, word):
        name, dot, event = word.partition('.')
        return f'{self.kept[name]}.{event}' if dot and name in self.kept else str(self.kept.get(word, '*' if word[0] == '$' else word))

    def expect(self, *want):
        def found():
            assert not self.error, self.error
            for i, event in enumerate(self.events):
                words = event.split(' ')
                if len(words) == len(want) and all(fnmatchcase(got, self.pattern(w)) for w, got in zip(want, words)):
                    self.kept |= {w: got for w, got in zip(want, words) if w[0] == '$' and '.' not in w}
                    del self.events[:i + 1]
                    return True
            return False
        self.session.wait(found, lambda: f'{" ".join(want)}, in {self.events}')

    def none(self, *what):
        there = [e for e in self.events if all(fnmatchcase(got, self.pattern(w)) for w, got in zip(what, e.split(' ')))]
        assert not there, f'{there} came'

    def drop(self):
        """The events so far say nothing."""
        self.events.clear()

    def fails(self, *want):
        assert self.error == ' '.join(want), f'the error {self.error}, not {want}'
        self.close()

    def pipe(self, *names):
        self.kept |= dict(zip((f'${name}' for name in names), os.pipe()))

    def write(self, file, data):
        with open(int(file), 'w') as stream:
            stream.write(data)

    def reads(self, file, want):
        with open(int(file)) as stream:
            assert (got := stream.read()) == want, f'{got}, not {want}'

    def buffer(self, name, width, height, color='ff808080', opaque='0'):
        size = int(width) * int(height)
        file = os.memfd_create('buffer')
        os.write(file, bytes.fromhex(color)[::-1] * size)
        if 'shm' not in self.names:
            self.bind('shm', 'wl_shm')
        self('shm.create_pool', 'pool', str(file), str(size * 4))
        self('pool.create_buffer', name, '0', width, height, str(int(width) * 4), opaque)

    def surface(self, name):
        if 'compositor' not in self.names:
            self.bind('compositor', 'wl_compositor')
            self.bind('wm', 'xdg_wm_base')
        self('compositor.create_surface', name)

    def show(self, name, width='320', height='200'):
        """Answers the first configure of a surface with a role, and draws."""
        self.events = [e for e in self.events if e != f'{name}.xdg.configure']
        self(f'{name}.commit')
        self.session.wait(lambda: f'{name}.xdg.configure' in self.events, f'the first configure of {name}')
        self.buffer(f'{name}.buffer', width, height)
        self(f'{name}.attach', f'{name}.buffer', '0', '0')
        self(f'{name}.damage', '0', '0', width, height)
        self(f'{name}.commit')

    def popup(self, name, parent, positioner, width, height):
        self.surface(name)
        self('wm.get_xdg_surface', f'{name}.xdg', name)
        self(f'{name}.xdg.get_popup', f'{name}.pop', f'{parent}.xdg', positioner)
        self.show(name, width, height)

    def bar(self, name, height='40', layer='2'):
        """A layer surface at the top of the first monitor, with space of its own."""
        self.surface(name)
        self.bind('layers', 'zwlr_layer_shell_v1')
        self('layers.get_layer_surface', f'{name}.xdg', name, 'null', layer, name)
        self(f'{name}.xdg.set_size', '0', height)
        self(f'{name}.xdg.set_anchor', str(1 | 4 | 8))
        self(f'{name}.xdg.set_exclusive_zone', height)
        self.show(name, '1280', height)

    def window(self, name, width='320', height='200'):
        self.surface(name)
        self('wm.get_xdg_surface', f'{name}.xdg', name)
        self(f'{name}.xdg.get_toplevel', f'{name}.top')
        self(f'{name}.top.set_app_id', name)
        self.show(name, width, height)
