#!/usr/bin/env python3
"""A rule or a setting that changes while a bar is mapped reaches the bar at once."""
import json
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402

NAME = 'shale-layer-smoke'
# The command, and the blur of the bar after it: whether it is of the background only, or None for no blur.
STEPS = [
    (('rule', '-a', NAME, 'blur=true'), False),
    (('config', 'blur.xray', 'true'), True),
    (('config', 'blur.enabled', 'false'), None),
    (('config', 'blur.enabled', 'true'), True),
    (('rule', '-r', 'all'), None),
    (('rule', '-a', NAME, 'blur=true', 'blur_xray=false'), False),
]

with Session('config("blur.enabled", true)\nconfig("blur.xray", false)\n') as session:
    bar = subprocess.Popen([os.environ['LAYER_SHELL_CLIENT_BIN']], env=session.env, stdout=subprocess.PIPE, text=True)
    assert any(line == 'mapped\n' for line in bar.stdout)
    wrong = []
    for command, want in STEPS:
        session.ipc(*command)
        nodes = [node for node in json.loads(session.ipc('query', '--blur'))['nodes'] if node['kind'] == 'layer']
        got = [node['bottom_layer_only'] for node in nodes]
        if got != [want] * (want is not None):
            wrong.append(f'{" ".join(command)}: {nodes}')
    # A layer has its own strength, not above that of the kernel; what is no strength leaves the global one.
    for text, want in (('3', 0.3), ('0', 0.0), ('12', 1.0), ('soft', 1.0), ('-1', 1.0)):
        session.ipc('rule', '-r', 'all')
        session.ipc('rule', '-a', NAME, 'blur=true', f'blur_strength={text}')
        nodes = [node for node in json.loads(session.ipc('query', '--blur'))['nodes'] if node['kind'] == 'layer']
        if [node['strength'] for node in nodes] != [want]:
            wrong.append(f'blur_strength={text}: {nodes}')
    bar.kill()
    bar.wait()
    assert not wrong, '\n' + '\n'.join(wrong)
