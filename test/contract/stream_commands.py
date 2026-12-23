#!/usr/bin/env python3
"""Commands over the event stream: what they answer, and that shale loses none of a client that sends many and
reads nothing. test/contract/stream.py has what a command changes."""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

LIST = 'args must be a list of 1 to 64 texts'


def check_answers(session):
    stream = Stream(session)
    stream.apply()
    ids = {w['app_id']: w['id'] for w in stream.windows.values()}
    # A command that fails is no broken stream: the connection stays.
    for args, error in (
            (None, LIST), ([], LIST), ('node', LIST), ({'node': 1}, LIST), (['node', 7], LIST), (['wm', 'a\0b'], LIST),
            (['wm'] * 65, LIST),
            (['nonsense'], "unknown subject 'nonsense'"),
            (['node', '--nonsense'], "unknown node flag '--nonsense'"),
            (['node', '4000000000', '-c'], 'no matching node'),
            (['subscribe'], 'subscribe requires a persistent connection')):
        stream.send(json.dumps({'type': 'do', 'id': 1, 'args': args}).encode() + b'\n')
        done = stream.apply()
        assert done == {'type': 'done', 'id': 1, 'ok': False, 'error': error, 'revision': stream.revision}, (args, done)
    # The id is any JSON value of the client, and one that is missing is null.
    for sent, back in (('"id":"a",', 'a'), ('"id":{"b":[1.5]},', {'b': [1.5]}), ('', None)):
        stream.send(b'{"type":"do",%s"args":["query","-D"]}\n' % sent.encode())
        done = stream.apply()
        assert done == {'type': 'done', 'id': back, 'ok': True, 'output': session.ipc('query', '-D'),
                        'revision': stream.revision}, done
    # A long output comes whole. A field of the state is cut at 2048 bytes.
    whole = stream.do('wm', '--dump-state')['output']
    assert len(whole) > 2048 and json.loads(whole), len(whole)
    # A split has a node id, and that number names no window.
    split = session.query('-T')['root']['id']
    assert session.ipc('node', split, '-E') == ''
    assert int(split, 16) not in ids.values() and stream.do('node', split, '-E')['error'] == 'no matching node'
    # Each kind of place for a window takes the id of the window.
    assert stream.do('node', '-f', str(ids['a']))['ok'] and stream.focus['window'] == ids['a']
    assert stream.do('node', str(ids['b']), '-f')['ok'] and stream.focus['window'] == ids['b']
    boxes = {name: stream.windows[str(ids[name])]['box'] for name in 'ab'}
    assert stream.do('node', str(ids['a']), '-s', str(ids['b']))['ok']
    assert (stream.windows[str(ids['a'])]['box'], stream.windows[str(ids['b'])]['box']) == (boxes['b'], boxes['a'])
    # The id is the same after the scratchpad, where no node command reaches a window. The node is another one.
    node = stream.windows[str(ids['a'])]['node']
    assert stream.do('node', str(ids['a']), '-f')['ok'] and stream.do('scratchpad', 'demote')['ok']
    assert stream.do('node', str(ids['a']), '-c')['error'] == 'no matching node'
    assert stream.do('scratchpad', 'toggle', 'last')['ok'] and stream.do('scratchpad', 'promote', 'last')['ok']
    assert stream.windows[str(ids['a'])]['node'] != node
    assert stream.do('node', str(ids['a']), '-g', 'marked=on')['ok']
    assert 'marked' in stream.windows[str(ids['a'])]['flags']
    stream.close()


def check_many(session):
    """Shale stops to read a client that does not read, so its commands wait in the socket. Then it gets each
    answer once, in order, and with the state of its revision."""
    stream = Stream(session)
    stream.apply()
    window = next(w['id'] for w in stream.windows.values() if w['app_id'] == 'b')
    stream.socket.settimeout(1)
    sent = 0
    try:
        while sent < 200000:
            on = 'on' if sent % 2 == 0 else 'off'
            rest = json.dumps({'type': 'do', 'id': sent, 'args': ['node', str(window), '-g', f'marked={on}']}).encode() + b'\n'
            while rest:
                rest = rest[stream.socket.send(rest):]
            sent += 1
    except TimeoutError:
        pass
    assert 100 < sent < 200000, sent
    session.query('--windows')  # shale serves the others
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


def main():
    with Session() as session:
        client = session.client()
        client('open', 'a')
        client('open', 'b')
        check_answers(session)
        check_many(session)


main()
