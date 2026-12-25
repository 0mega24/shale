# SPDX-License-Identifier: BSD-2-Clause
"""The Overview as its user has it: windows on some workspaces, the event stream, and the devices of the stage."""
from stage import Stage

GREY = '808080'
KEYS = {'left': 105, 'right': 106, 'up': 103, 'down': 108, 'enter': 28, 'esc': 1, 'tab': 15}
# One after the other on the workspaces of a monitor. a3, a5 and b2 have none.
WINDOWS = {'w1': 'a1', 'w2': 'a1', 'w3': 'a2', 'w4': 'a4', 'w5': 'b1'}


def lua(settings):
    """Settings as {name: value}; an underscore for the dot."""
    words = {True: 'true', False: 'false'}
    return ''.join(f'config("overview.{name}", "{words.get(value, value) if isinstance(value, bool) else value}")\n'
                   for name, value in settings.items())


class OverviewStage(Stage):
    def __init__(self, monitors=1, shown='a2', config='', **settings):
        spaces = [f'a{i}' for i in range(1, 6)] + ([f'b{i}' for i in range(1, 4)] if monitors == 2 else [])
        text = ''.join(f'workspace("{name}", {{"HEADLESS-{1 + (name[0] == "b")}"}})\n' for name in spaces)
        text += ''.join(f'rule("{window}", {{workspace = "{space}"}})\n' for window, space in WINDOWS.items() if space in spaces)
        text += 'config("animation.profile", "none")\nconfig("overview.dim_color", "#000000FF")\n'
        super().__init__(text + lua(settings) + config, WLR_HEADLESS_OUTPUTS=str(monitors))
        self.spaces, self.first = spaces, shown

    def __enter__(self):
        super().__enter__()
        for name, space in WINDOWS.items():
            if space in self.spaces:
                self.open(name)
        self.ipc('subspace', '-f', self.first)
        return self

    def overview(self, *words):
        self.ipc('overview', *(words or ('open',)))
        self.settle()

    def press_key(self, name):
        self.key(KEYS[name])
        self.settle()

    def names(self):
        return {id: window['app_id'] for id, window in self.stream.windows.items()}

    def cards(self):
        return {self.names()[id]: card['box'] for id, card in self.stream.cards.items()}

    def thumbnails(self, what='box'):
        """In the order of the line."""
        found = {self.stream.subspaces[id]['name']: thumbnail[what] for id, thumbnail in self.stream.thumbnails.items()}
        return {name: found[name] for name in self.spaces if name in found}

    def selected(self):
        return self.stream.overview and self.names().get(str(self.stream.overview['selected']))

    def shown(self, monitor='a'):
        return [s['name'] for s in self.stream.subspaces.values() if s['shown'] and s['name'][0] == monitor]

    def home(self, window):
        return self.windows()[window]['subspace']['name']

    def to_middle(self, box, dx=0, dy=0):
        self.look('HEADLESS-1', 0, 0, 1, 1)  # the stream has the new place at once, the pointer finds it with the next frame
        self.move(box['x'] + box['width'] // 2 + dx, box['y'] + box['height'] // 2 + dy)
        self.settle()

    def click(self, box, dx=0, dy=0):
        self.to_middle(box, dx, dy)
        self.press()
        self.release()
        self.settle()
