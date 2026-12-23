#!/usr/bin/env python3
"""What a rule or the user gives a window goes along when the window changes its place (shale-abk6.6)."""
import json
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from desktop_session import DesktopSession, wait_until  # noqa: E402

CONFIG = '''
config("blur.enabled", true)
rule("a", {opacity = 0.4, corner = 9, border = "off", layer = "above"})
rule("b", {blur = "on", opacity = 0.7})
rule("starts-hidden", {state = "scratch", border = "off", layer = "above", marked = true})
'''
# a and b are side by side on the shown desktop, c is on a hidden one.
MOVES = [
    ('swap', ['node', 'a', '-s', 'b']),
    ('swap with a hidden desktop', ['node', 'a', '-s', 'c']),
    ('rotate the windows forward', ['node', 'a', '-C', 'forward']),
    ('rotate the windows back', ['node', 'a', '-C', 'backward']),
    ('drop on the middle', ['node', 'a', '-D', 'b', 'center']),
    ('drop on an edge', ['node', 'a', '-D', 'b', 'east']),
    ('swap the desktops', ['desktop', 'shown', '-s', 'hidden']),
    ('to another desktop', ['node', 'a', '-d', 'hidden']),
    ('float', ['node', 'a', '-t', 'floating']),
    ('back to a tile', ['node', 'a', '-t', 'tiled']),
]


def nodes(tree):
    if tree is None:
        return []
    if tree['type'] == 'leaf':
        return [tree] if tree['client'] else []
    return nodes(tree['first_child']) + nodes(tree['second_child'])


with DesktopSession(CONFIG, input_first=False) as session:
    def windows():
        return {w['app_id']: w for w in json.loads(session.ipc('query', '--windows'))}

    def traits():
        found = {}
        for app, window in windows().items():
            node = json.loads(session.ipc('query', '-T', '-n', window['id']))['root']
            found[app] = {key: node[key] for key in ('effects', 'layer', 'flags')}
        return found

    def run(args):
        ids = {app: w['id'] for app, w in windows().items()}
        session.ipc(*[ids.get(arg, arg) for arg in args])

    session.ipc('monitor', '-d', 'shown', 'hidden')
    for app in 'abc':
        session.start([os.environ['HEADLESS_CLIENT_BIN']], app, extra={'SHALE_HEADLESS_APP_ID': app})
        wait_until(lambda app=app: app in windows(), desc=app)
    run(['node', 'c', '-d', 'hidden'])
    run(['node', 'a', '-g', 'marked=on'])
    run(['node', 'b', '-g', 'locked=on'])
    want = traits()
    assert want['a'] != want['b'] != want['c'] != want['a'], want
    failures = []
    for name, move in MOVES:
        try:
            run(move)
        except subprocess.CalledProcessError as error:
            failures.append(f'{name}: {error}')
            continue
        got = traits()
        if got != want:
            failures += [f'{name}: {app} has {got.get(app)}, not {want[app]}' for app in want if got.get(app) != want[app]]
            want = got  # the next row checks its own move only
    run(['node', 'a', '-f'])
    for command in ('demote', 'toggle', 'promote'):
        run(['scratchpad', command, 'pad'])
    want['a'] = {**want['a'], 'flags': ['locked', *want['a']['flags']]}  # promote locks the window
    if traits() != want:
        failures.append(f"scratchpad and back: a has {traits()['a']}, not {want['a']}")
    # A window that opens in the scratchpad has its first cell only after promote.
    app = 'starts-hidden'
    session.start([os.environ['HEADLESS_CLIENT_BIN']], app, extra={'SHALE_HEADLESS_APP_ID': app})

    def shown_and_promoted():
        run(['scratchpad', 'toggle', app])
        try:
            run(['scratchpad', 'promote', app])
        except subprocess.CalledProcessError:
            return False  # it is not mapped yet
        return True

    wait_until(shown_and_promoted, desc=app)
    got = traits()[app]
    if (got['layer'], got['flags']) != ('above', ['locked', 'marked', 'borderless']):
        failures.append(f'opens in the scratchpad: {got}')
    # The capture client picks the window from the list that a taskbar reads.
    for name in ('b', app):
        client, log = session.start([os.environ['EXT_IMAGE_COPY_CLIENT_BIN'], name], f'capture-{name}')
        if client.wait(20) != 0:
            failures.append(f'{name} is not in the window list: {log.read_text().strip()}')
    assert not failures, '\n'.join(failures)
