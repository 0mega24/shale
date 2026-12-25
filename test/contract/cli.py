#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The command lines of shale and shalec, and what shalec makes of each answer and of a connection that ends."""
import json
import os
import re
import select
import socket
import subprocess
import tempfile
import threading

SHALE, SHALEC = os.environ['SHALE_BIN'], os.environ['SHALEC_BIN']
FULL = '{"type":"full","revision":1}\n'
HELLO = '{"type":"hello","protocol":2,"version":"0"}\n{"type":"a word of a later version"}\n'
OUTPUT = 'é "\\\t\n' * 100000
UNREAD = object()  # the peer closes before it has read the request, which breaks the connection

# The status, and what the output and the errors match.
LINES = [
    ([SHALE, '--help'], 0, '.*--version', '$'),
    ([SHALE, '-h'], 0, '.*--version', '$'),
    ([SHALE, '--version'], 0, r'shale \d+\.\d+\.\d+ \(wlroots ', '$'),
    ([SHALE, '--no-such-option'], 2, '$', '.*no-such-option'),
    ([SHALE, 'stray'], 2, '$', ".*unexpected argument 'stray'"),
    ([SHALEC, '--help'], 0, 'usage: ', '$'),
    ([SHALEC, '--version'], 0, r'shalec \d+\.\d+\.\d+\n$', '$'),
    ([SHALEC], 2, '$', 'usage: '),
    ([SHALEC, 'watch', 'more'], 2, '$', '.*watch takes only --once'),
    ([SHALEC, 'watch', '--once', 'more'], 2, '$', '.*watch takes only --once'),
    ([SHALEC, 'query', '-T'], 1, '$', 'connect: '),  # nobody listens yet
    (['env', '-u', 'SHALE_STREAM', '-u', 'XDG_RUNTIME_DIR', SHALEC, 'query', '-T'], 1, '$', '.*XDG_RUNTIME_DIR is not set'),
    # No output: the socket would get its number, and a watch would never end
    (['sh', '-c', 'exec "$0" "$@" >&-', SHALEC, 'query', '-T'], 1, '$', '.*stdout is closed'),
    (['sh', '-c', 'exec "$0" "$@" >&-', SHALEC, 'watch'], 1, '$', '.*stdout is closed'),
]


def done(**fields):
    return HELLO + json.dumps({'type': 'done', 'id': None, **fields, 'revision': 1}) + '\n'


# The words, what the peer answers, and the status, the output and the errors of shalec. None: it sends nothing.
ANSWERS = [
    (['query', '-T'], done(ok=True, output='answer'), 0, 'answer', ''),
    (['lua', 'é"\\', ''], done(ok=True, output=''), 0, '', ''),
    (['query', '-T'], done(ok=True, output=OUTPUT), 0, OUTPUT, ''),
    (['wm', 'x' * 65505], done(ok=True, output=''), 0, '', ''),  # the longest line
    (['wm', 'x' * 65506], None, 1, '', 'the command is longer than 65535 bytes'),
    (['lua', *'x' * 63], done(ok=True, output=''), 0, '', ''),
    (['lua', *'x' * 64], None, 1, '', 'a command has at most 64 words'),
    (['wm', b'\xff'], None, 1, '', 'not valid UTF-8'),
    (['node', '-f'], done(ok=False, error='no é'), 1, '', 'no é\n'),
    (['node', '-f'], '{"type":"error","message":"too many"}\n', 1, '', 'too many\n'),
    (['node', '-f'], HELLO, 1, '', 'closed before the answer'),
    (['node', '-f'], done(ok=True, output='answer')[:-20], 1, '', 'closed before the answer'),
    (['node', '-f'], UNREAD, 1, '', 'Connection reset'),
    (['watch'], HELLO, 0, HELLO, ''),
    (['watch'], '{"type":"error","message":"too many"}\n', 1, '{"type":"error","message":"too many"}\n', ''),
    (['watch'], UNREAD, 1, HELLO, 'Connection reset'),
    (['watch', '--once'], HELLO + FULL + '{"type":"patch"}\n', 0, FULL, ''),
    (['watch', '--once'], '{"type":"error","message":"too many"}\n', 1, '{"type":"error","message":"too many"}\n', ''),
    (['watch', '--once'], HELLO, 1, '', 'closed before the answer'),
]


def serve(server, answer, got):
    connection = server.accept()[0]
    got.append(b'')
    with connection:
        if answer is UNREAD:
            select.select([connection], [], [])
            connection.sendall(HELLO.encode())
            return
        got[0] = connection.makefile('rb').readline()
        try:
            connection.sendall((answer or '').encode())
        except BrokenPipeError:
            assert answer is None


def main():
    wrong = []
    trial = SHALE + '-trial'  # beside the program, so it stays for the second run
    if not os.path.exists(trial):
        open(trial, 'w').close()
        raise AssertionError('the first run is red on purpose')
    with tempfile.TemporaryDirectory(prefix='shale-') as folder:
        path = f'{folder}/stream'
        env = os.environ | {'SHALE_STREAM': path}
        for words, status, output, errors in LINES:
            run = subprocess.run(words, env=env, capture_output=True, text=True, timeout=20)
            if run.returncode != status or not re.match(output, run.stdout, re.S) or not re.match(errors, run.stderr, re.S):
                wrong.append(f'{words}: {run}')
        server = socket.socket(socket.AF_UNIX)
        server.bind(path)
        server.listen()
        for words, answer, status, output, errors in ANSWERS:
            got = []
            peer = threading.Thread(target=serve, args=(server, answer, got), daemon=True)
            peer.start()
            run = subprocess.run([SHALEC, *words], env=env, capture_output=True, timeout=20)
            if not got:  # shalec has ended without a connection
                with socket.socket(socket.AF_UNIX) as other:
                    other.connect(path)
            peer.join(20)
            sent = json.loads(got[0]) if got[0] else None
            want = {'type': 'watch'} if words[0] == 'watch' else {'type': 'do', 'args': words}
            if answer in (None, UNREAD):
                want = None
            if (run.returncode, run.stdout.decode(), sent) != (status, output, want) or errors not in run.stderr.decode() or run.stderr and not errors:
                wrong.append(f'{str(words)[:60]} with {str(answer)[-60:]!r}: {run.returncode}, {run.stdout[-60:]}, {run.stderr[:200]}, sent {str(sent)[:80]}')
        # Nobody reads the output any more: it ends, without a change of shale and also where SIGPIPE is ignored, as in
        # a systemd unit. Else it would keep its place for ever.
        for words in ['watch'], ['query', '-T']:
            run = subprocess.Popen([SHALEC, *words], env=env, stdout=subprocess.PIPE, restore_signals=False)
            with server.accept()[0] as connection:
                connection.recv(4096)
                if words == ['watch']:
                    connection.sendall(HELLO.encode())
                    run.stdout.readline()
                run.stdout.close()
                if words != ['watch']:
                    connection.sendall(done(ok=True, output='answer').encode())
                try:
                    status = run.wait(5)
                except subprocess.TimeoutExpired:
                    status = 'still there'
                    run.kill()
            if status != 1:
                wrong.append(f'{words} without a reader: {status}')
    assert not wrong, '\n' + '\n'.join(wrong)


main()
