#!/usr/bin/env python3
"""What happens on one screen draws no frame on the others (shale-uhce.3)."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402

RULES = ''.join(f'rule("{screen}{i}", {{desktop = "{screen}"}})\n' for screen in 'abc' for i in range(4))
RULES += ''.join(f'rule("{screen}{i}", {{state = "floating"}})\n' for screen in 'abc' for i in (2, 3))
CHANGES = {  # on the first screen, and the window that gets the focus
    'the focus goes to another tile': 'a1',
    'the focus goes to the window that has it': 'a1',
    'the focus goes to a floating window': 'a2',
    'the focus goes to a floating window that lies below another': 'a3',
    'the focus goes back to a tile': 'a0',
}

with Session('config("blur.enabled", true)\nconfig("opacity.default", 0.9)\n' + RULES, WLR_HEADLESS_OUTPUTS='3') as session:
    for i, screen in enumerate('abc', 1):
        session.ipc('monitor', f'HEADLESS-{i}', '-d', screen)
    client = session.client()
    for screen in 'cba':
        for i in range(4):
            client('open', f'{screen}{i}')

    def frames():
        """Of each screen, once they stand still."""
        before = None
        while before != (before := session.query('--perf')['screens']):
            time.sleep(.1)
        return [before[f'HEADLESS-{i}']['frames_rendered'] for i in (1, 2, 3)]

    ids = {w['app_id']: w['id'] for w in session.query('--windows')}
    session.ipc('node', '-f', ids['a0'])
    for change, window in CHANGES.items():
        before = frames()
        session.ipc('node', '-f', ids[window])
        time.sleep(.1)
        drawn = [now - then for now, then in zip(frames(), before)]
        assert drawn[1:] == [0, 0], f'{change}: the screens draw {drawn} frames'
        assert (drawn[0] > 0) == ('has it' not in change), f'{change}: the first screen draws {drawn[0]} frames'
    client.kill()
