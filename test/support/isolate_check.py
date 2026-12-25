#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Two isolated programs can listen on the same X display at the same time."""
import os
import socket
import subprocess
import sys

LISTEN = '''
import os, socket
os.makedirs('/tmp/.X11-unix', exist_ok=True)
held = [socket.socket(socket.AF_UNIX) for _ in range(2)]
held[0].bind('/tmp/.X11-unix/X0')
held[1].bind('\\0/tmp/.X11-unix/X0')
print('listening', flush=True)
input()
'''
interfaces = [name for _, name in socket.if_nameindex()]
assert interfaces == ['lo'], f'Meson did not isolate this test: it sees {interfaces}'
assert not os.path.exists('/tmp/.X11-unix/X0'), 'this test sees an X display of the host'
servers = [subprocess.Popen([sys.argv[1], sys.executable, '-c', LISTEN], text=True,
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE) for _ in range(2)]
answers = [server.stdout.readline().strip() for server in servers]
for server in servers:
    server.communicate('\n')
assert answers == ['listening'] * 2, f'both must listen on display 0: {answers}'
assert [server.returncode for server in servers] == [0, 0], 'an isolated program failed'
