#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The example in docs/stream.md is what shale says, and `shalec watch` prints the same lines."""
import json
import os
import re
import socket
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402
from stream import Stream  # noqa: E402

DOC = Path(__file__).resolve().parents[2]/'docs/stream.md'
CONFIG = 'monitor("unknown:unknown:HEADLESS-1", {name = "main"}) workspace("1", {"main"}) workspace("2", {"main"})'
# What a line of the example that starts with # stands for.
EVENTS = {'an editor opens': ('open', 'editor'), 'the editor closes': ('close', 'editor')}


def example():
    """The lines as pairs: shale, client or event, and what follows. An indented line goes on with the last one."""
    block = next(b for b in re.findall(r'```\n(.*?)```', DOC.read_text(), re.S) if '"hello"' in b)
    lines = re.sub(r'\n +', '', block).strip().splitlines()
    return [('event', line[2:]) if line[0] == '#' else tuple(re.split(': +', line, maxsplit=1)) for line in lines]


def same(message):
    """Without what differs from one run or version to the next."""
    text = re.sub(r'"identifier": "[0-9a-f]{32}"', '"identifier": "?"', re.sub(r'"pid": [1-9]\d*', '"pid": 1', json.dumps(message)))
    return {key: value for key, value in json.loads(text).items() if key not in ('revision', 'version')}


def check_example(session):
    client = session.client()
    stream = Stream(session, watch=False)
    printed = subprocess.Popen([os.environ['SHALEC_BIN'], 'watch'], env=session.env, stdout=subprocess.PIPE, text=True)
    revision = 0
    lines = example()
    assert [who for who, _ in lines].count('shale') > 5, lines
    for who, text in lines:
        if who == 'event':
            client(*EVENTS[text])
        elif who == 'client':
            stream.send(text.encode() + b'\n')
        else:
            want = json.loads(text)
            if want['type'] == 'hello':  # Stream has read and checked its own
                assert same(json.loads(printed.stdout.readline())) == same(want)
                continue
            got = stream.read()
            assert same(got) == same(want), f'shale says\n{json.dumps(got, separators=(",", ":"))}\nand not\n{text}'
            assert want['revision'] >= revision, text
            revision = want['revision']
            if want['type'] != 'done':  # the answer is for the one that asked
                assert json.loads(printed.stdout.readline()) == got
    return printed


def check_refused(session):
    """The reason is printed, and the status tells a script."""
    path = str(session.path/'refuses')
    with socket.socket(socket.AF_UNIX) as server:
        server.bind(path)
        server.listen()
        watch = subprocess.Popen([os.environ['SHALEC_BIN'], 'watch'], env=session.env | {'SHALE_STREAM': path},
                                 stdout=subprocess.PIPE)
        connection, _ = server.accept()
        connection.sendall(b'{"type":"error","message":"too many clients"}\n')
        connection.close()
        assert (watch.communicate(timeout=10)[0], watch.returncode) == (b'{"type":"error","message":"too many clients"}\n', 1)


def main():
    with Session(CONFIG) as session:
        check_refused(session)
        printed = check_example(session)
    assert (printed.communicate(timeout=10)[0], printed.returncode) == ('', 0), 'shalec does not end with shale'


main()
