#!/usr/bin/env python3
"""monitor.primary is a list: the first connected monitor of it is the primary one, else the top-left one. The stream, a
query and the prompt of a lock agree about it, and the windows of a monitor that left go to the one of the list."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed  # noqa: E402
from stage import Stage  # noqa: E402
from stream import Stream  # noqa: E402

PLACES = {'laptop': (1280, 720), 'desk': (2560, 720), 'tv': (0, 720), 'crt': (1280, 0)}  # HEADLESS-1 and so on
IDS = {name: f'unknown:unknown:HEADLESS-{i}' for i, name in enumerate(PLACES, 1)}
CONFIG = 'config("monitor.primary", {"desk", "laptop"})\n' + ''.join(
    f'monitor("{IDS[name]}", {{name = "{name}", pos = {{{x}, {y}}}}})\n' for name, (x, y) in PLACES.items()) + '''
workspace("home", {"laptop"}, {"desk"}, {"crt"}) workspace("film", {"tv", "any"})
'''
# The steps, the primary monitor after them, and the setting when they change it.
ROWS = [
    ('the laptop alone', '', 'laptop', 'desk; laptop'),
    ('docked', 'monitors SIGUSR2 2', 'desk', None),
    ('undocked', 'monitors SIGHUP 1', 'laptop', None),
    ('a TV on the left', 'monitors SIGUSR2 2; ipc monitor desk --enabled false; monitors SIGUSR2 2', 'laptop', None),
    ('a CRT above', 'monitors SIGUSR2 3', 'laptop', None),
    ('docked with both', 'ipc monitor desk --enabled true', 'desk', None),
    ('a lock', 'hand: lock; prompt desk', 'desk', None),
    ('it goes under the lock', 'ipc monitor desk --enabled false; prompt laptop', 'laptop', None),
    ('and is back', 'ipc monitor desk --enabled true; prompt desk', 'desk', None),
    ('another choice under the lock', 'ipc monitor tv --primary; prompt tv', 'tv', f'{IDS["tv"]}; desk; laptop'),
    ('one of the list comes first, and is there once', 'ipc monitor laptop --primary; prompt laptop; hand: unlock', 'laptop',
     f'{IDS["laptop"]}; {IDS["tv"]}; desk'),
    ('as text', 'ipc config monitor.primary gone;desk', 'desk', 'gone;desk'),
    ('its subspace goes to the primary', 'ipc subspace -f film; a: open a; on a tv; ipc monitor tv --enabled false; on a desk', 'desk', None),
    ('and along with it', 'ipc monitor crt --primary; on a crt', 'crt', f'{IDS["crt"]}; gone; desk'),
    ('none of the list is here: the top-left one', 'ipc monitor laptop --primary; on a laptop; ipc config monitor.primary gone', 'crt', 'gone'),
    ('it moves away', 'ipc monitor crt --pos 5120,2000', 'laptop', None),
]


class Desk(Stage):
    def prompt(self, name):
        """The lock surface of this monitor gets the keys."""
        surface = f'key HEADLESS-{list(PLACES).index(name) + 1} 30 1'

        def typed():
            self.hand.events.clear()
            self.key(30)
            self.settle()
            return surface in self.hand.events
        self.until(typed, lambda: f'the prompt on {name}: {self.hand.events}')

    def on(self, window, name):
        self.until(lambda: self.windows()[window]['monitor']['name'] == name,
                   lambda: f'{window} on {name}, not {self.windows()[window]["monitor"]["name"]}')


def main():
    wrong = []
    with Desk(CONFIG, WLR_HEADLESS_OUTPUTS='1') as stage:
        stage.named['hand'] = stage.hand
        stage.hand('listen', 'keyboard')
        stage.start('a')
        for what, steps, primary, setting in ROWS:
            try:
                stage.do(steps)
            except AssertionError as error:
                wrong.append(f'{what}: {error}')
            stream = Stream(stage)
            stream.apply()
            stream.close()
            told = [m['name'] for m in stream.monitors.values() if m['primary']]
            asked = [m['name'] for m in stage.query('-M', '--json') if m['primary']]
            if not told == asked == [primary]:
                wrong.append(f'{what}: the stream has {told}, a query {asked}, not {primary}')
            if setting is not None and (now := stage.ipc('config', 'monitor.primary').strip()) != setting:
                wrong.append(f'{what}: the setting is {now}, not {setting}')
        for bad in ('desk;;laptop', 'desk;'):
            try:
                stage.ipc('config', 'monitor.primary', bad)
                wrong.append(f'{bad} is a list')
            except Failed:
                pass
        log = stage.log.read_text()
        wrong += [line for line in log.splitlines() if 'config:' in line]
    assert not wrong, '\n'.join(wrong)


main()
