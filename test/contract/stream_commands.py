#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Commands over the event stream: what they answer, and that shale loses none of a client that sends many and
reads nothing. test/contract/stream_changes.py has what a command changes."""
import ctypes
import json
import os
import select
import socket
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Session  # noqa: E402
from stream import Stream  # noqa: E402

LIST = 'args must be a list of 1 to 64 texts'


def check_answers(session, client):
    stream = Stream(session)
    stream.apply()
    ids = {w['app_id']: w['id'] for w in stream.windows.values()}
    # A command that fails is no broken stream: the connection stays.
    for args, error in (
            (None, LIST), ([], LIST), ('node', LIST), ({'node': 1}, LIST), (['node', 7], LIST), (['wm', 'a\0b'], LIST),
            (['wm'] * 65, LIST),
            (['nonsense'], "unknown subject 'nonsense'"),
            *(([subject, '--nonsense'], f"unknown {subject} flag '--nonsense'")
              for subject in ('node', 'subspace', 'monitor', 'query', 'rule', 'wm')),
            (['scratchpad', 'nonsense'], "unknown scratchpad verb 'nonsense'"),
            (['node', '4000000000', '-c'], 'no matching node')):
        stream.send(json.dumps({'type': 'do', 'id': 1, 'args': args}).encode() + b'\n')
        done = stream.apply()
        assert done == {'type': 'done', 'id': 1, 'ok': False, 'error': error, 'revision': stream.revision}, (args, done)
    # The id is any JSON value of the client, and one that is missing is null.
    for sent, back in (('"id":"a",', 'a'), ('"id":{"b":[1.5]},', {'b': [1.5]}), ('', None)):
        stream.send(b'{"type":"do",%s"args":["query","--effects"]}\n' % sent.encode())
        done = stream.apply()
        assert done == {'type': 'done', 'id': back, 'ok': True, 'output': session.ipc('query', '--effects'),
                        'revision': stream.revision}, done
    # A long output comes whole. A field of the state is cut at 2048 bytes.
    for _ in range(10):
        assert stream.do('rule', '-a', 'x' * 250, 'state=floating')['ok']
    assert stream.do('rule', '-l')['output'].count('x' * 250) == 10
    # A split has no id: a window of it names it.
    tree = session.query('-T')['root']
    split = f"{ids['a']}.parent"
    assert 'id' not in tree
    assert {child['id'] for child in tree['children']} == {hex(id) for id in ids.values()}, tree
    assert session.ipc('node', split, '-E') == '' and stream.do('node', split, '-E')['ok']
    assert stream.do('node', split, '-f')['ok'] is False
    # Each kind of place for a window takes the id of the window.
    assert stream.do('node', '-f', str(ids['a']))['ok'] and stream.focus['window'] == ids['a']
    assert stream.do('node', str(ids['b']), '-f')['ok'] and stream.focus['window'] == ids['b']
    boxes = {name: stream.windows[str(ids[name])]['box'] for name in 'ab'}
    assert stream.do('node', str(ids['a']), '-s', str(ids['b']))['ok']
    assert (stream.windows[str(ids['a'])]['box'], stream.windows[str(ids['b'])]['box']) == (boxes['b'], boxes['a'])
    # The id is the same after the scratchpad, where a node command for a window of a workspace says why not.
    assert stream.do('node', str(ids['a']), '-f')['ok'] and stream.do('scratchpad', 'move')['ok']
    assert 'it is in the scratchpad' in stream.do('node', str(ids['a']), '-t', 'floating')['error']
    assert stream.do('scratchpad', 'toggle', 'last')['ok'] and stream.do('scratchpad', 'move')['ok']
    assert stream.do('node', str(ids['a']), '-g', 'marked=on')['ok']
    assert 'marked' in stream.windows[str(ids['a'])]['flags']
    check_locked(session, client, stream)
    stream.close()


def check_alone(session):
    """A client that only runs commands gets the answers and no state, until it asks for it."""
    stream = Stream(session, watch=False)
    stream.send(b'{"type":"a word of a later version"}\n')
    for number, (args, ok) in enumerate(((['config', 'outer_gap', '7'], True), (['nonsense'], False), (['config', 'outer_gap'], True))):
        stream.send(json.dumps({'type': 'do', 'id': number, 'args': args}).encode() + b'\n')
        done = stream.read()
        assert (done['type'], done['id'], done['ok']) == ('done', number, ok), done
    assert done['output'].strip() == '7', done
    stream.send(b'{"type":"watch"}\n')
    assert stream.apply()['type'] == 'full' and stream.revision >= done['revision']
    stream.close()


def check_locked(session, client, stream):
    """A locked window refuses each close, in the tree and in the scratchpad, until it is unlocked or killed."""
    session.ipc('rule', '-a', 'c', 'protected=on')

    def opened(client):
        client('open', 'c')
        stream.until(lambda windows: any(w['app_id'] == 'c' for w in windows.values()))
        return str(next(w['id'] for w in stream.windows.values() if w['app_id'] == 'c'))

    def stays():
        client('sync')
        return 'closed c' not in client.events
    window = opened(client)
    assert 'node -g protected=off' in stream.do('node', window, '-c')['error'] and stays()
    assert stream.do('node', window, '-f')['ok'] and stream.do('scratchpad', 'move', 'pad')['ok']
    assert stream.do('scratchpad', 'toggle', 'pad')['ok']
    assert 'node -g protected=off' in stream.do('node', '-c')['error'] and stays()
    # Back from the scratchpad it is as it was: locked, and with the flag off it closes.
    assert stream.do('scratchpad', 'move')['ok']
    assert stream.do('node', window, '-c')['error'] and stays()
    assert stream.do('node', window, '-g', 'protected=off')['ok'] and stream.do('node', window, '-c')['ok']
    session.wait(lambda: 'closed c' in client.events, 'the window to close')
    stream.until(lambda windows: window not in windows)
    # A kill ends its client, so the window is of another one.
    client = session.client()
    assert stream.do('node', opened(client), '-k')['ok']
    client.process.wait(HANG)
    stream.until(lambda windows: all(w['app_id'] != 'c' for w in windows.values()))
    session.ipc('rule', '-r', 'all')


def shale_end(session, path):
    """Shale's end of the only connection to its stream."""
    pid = session.server.pid
    process = os.pidfd_open(pid)
    for name in os.listdir(f'/proc/{pid}/fd'):
        fd = ctypes.CDLL(None).syscall(438, process, int(name), 0)  # pidfd_getfd
        if fd < 0:
            continue  # closed since listdir()
        if not os.readlink(f'/proc/self/fd/{fd}').startswith('socket:'):
            os.close(fd)
            continue
        end = socket.socket(fileno=fd)
        if end.getsockname() == path and not end.getsockopt(socket.SOL_SOCKET, socket.SO_ACCEPTCONN):
            os.close(process)
            return end
    raise AssertionError('shale has no connection to its stream')


def check_many(session):
    """Shale stops to read a client that does not read, so its commands wait in the socket. Then it gets each
    answer once, in order, and with the state of its revision."""
    stream = Stream(session)
    stream.apply()
    window = next(w['id'] for w in stream.windows.values() if w['app_id'] == 'b')
    shale = shale_end(session, stream.socket.getpeername())
    stream.socket.settimeout(1)
    sent = pauses = 0
    rest = b''
    while True:
        if not rest:
            on = 'on' if sent % 2 == 0 else 'off'
            rest = json.dumps({'type': 'do', 'id': sent, 'args': ['node', str(window), '-g', f'marked={on}']}).encode() + b'\n'
        try:
            rest = rest[stream.socket.send(rest):]
            sent += not rest
        except TimeoutError:
            if not select.select([], [shale], [], 0)[1]:
                break  # no room for a command, and none for an answer
            pauses += 1
            assert pauses < 10, f'shale has room for answers and takes no command after {sent}'
        assert sent < 200000, 'shale takes commands without end'
    shale.close()
    session.ipc('query', '-T')  # shale serves the others
    stream.socket.settimeout(10)
    other = Stream(session)
    other.apply()
    assert other.do('node', str(window), '-l', 'above')['ok']
    for number in range(sent + 1):
        if number == sent:
            stream.send(rest)  # the line that did not fit
        done = stream.apply()
        while done['type'] != 'done':
            done = stream.apply()
        assert done['ok'] and done['id'] == number, (number, done)
        assert ('marked' in stream.windows[str(window)]['flags']) == (number % 2 == 0), number
    print(f'{sent} commands before the socket was full')


def check_slow(session):
    """A client reads nothing while another one changes the state, before and after its command. The one patch that
    it gets then is newer than its command, and the answer after it says so."""
    slow, other = Stream(session), Stream(session)
    slow.apply()
    other.apply()
    window = str(next(w['id'] for w in other.windows.values() if w['app_id'] == 'b'))

    def change(times):
        for number in range(times):
            assert other.do('node', window, '-g', 'marked=' + ('off' if number % 2 else 'on'))['ok']
    change(1000)
    slow.send(b'{"type":"do","id":1,"args":["nonsense"]}\n')
    change(3)
    read = 1
    while slow.apply()['type'] != 'done':
        read += 1
    assert read < 1000, 'the socket was never full'
    assert slow.revision == other.revision and slow.windows == other.windows
    done = slow.do('nonsense')
    assert done['revision'] == slow.revision, done
    slow.close()
    other.close()


def main():
    with Session() as session:
        client = session.client()
        client('open', 'a')
        client('open', 'b')
        session.leave_stream()
        check_many(session)  # first: it needs the only connection
        check_alone(session)
        check_answers(session, client)
        check_slow(session)


main()
