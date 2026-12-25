#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""layout() in init.lua: a Lua function gives the tiled windows of a subspace their boxes.

lua_layouts.py commands|pointer|errors|reload"""
import shutil
import signal
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'test/support'))
from session import Failed  # noqa: E402
from stage import Stage  # noqa: E402

# The line that names a layout can stand above the one that makes it.
CONFIG = '''config{["corner.radius"] = 0, ["layout.default"] = "even_columns"}
workspace("one", {"HEADLESS-1"}) workspace("two", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})
plugin("even_columns") plugin("master_stack") plugin("centered_master", {ratio = 0.6})
calls = 0
layout("counts", function(area, windows)
    calls = calls + 1
    local boxes = {}
    for i in ipairs(windows) do boxes[i] = {x = (i - 1) * 200, y = 0, width = 200, height = area.height} end
    return boxes
end)
-- No answer for three windows.
layout("not_three", function(area, windows)
    if #windows == 3 then return nil end
    local boxes = {}
    for i in ipairs(windows) do boxes[i] = {x = 0, y = (i - 1) * 100, width = area.width, height = 100} end
    return boxes
end)
command("calls", function() return calls end)
command("twice", function() shale.run("subspace", "-l", "master_stack") return shale.run("node", "-v", "west") end)
'''
# `tiles` has the windows from the left and then from the top, each with x,y,width,height. The monitor is 1280x720.
COMMANDS = [
    ('even_columns share the width', 'open a; tiles a 0,0,1280,720; open b; tiles a 0,0,640,720 b 640,0,640,720; open c; '
     'tiles a 0,0,427,720 b 427,0,426,720 c 853,0,427,720; close b; tiles a 0,0,640,720 c 640,0,640,720; layout even_columns'),
    ('the other two', 'open a; open b; open c; ipc subspace -l master_stack; layout master_stack; tiles a 0,0,640,720 b 640,0,640,360 c 640,360,640,360; '
     'ipc subspace -l centered_master; tiles c 0,0,256,720 a 256,0,768,720 b 1024,0,256,720; open d; '
     'tiles c 0,0,256,720 a 256,0,768,720 b 1024,0,256,360 d 1024,360,256,360'),
    ('a window opens after the one with the focus', 'open a; open b; node a -f; open c; tiles a 0,0,427,720 c 427,0,426,720 b 853,0,427,720'),
    ('next and prev turn between monocle and the one of the config', 'open a; open b; ipc subspace -l next; layout monocle; tiles a 0,0,1280,720 b 0,0,1280,720; '
     'ipc subspace -l prev; layout even_columns; tiles a 0,0,640,720 b 640,0,640,720; ipc subspace -l tree; layout tree'),
    ('the focus goes along the boxes', 'open a; open b; open c; ipc subspace -l master_stack; node -f north; focus b; node -f west; focus a; node -f east; focus b; '
     'node -f south; focus c'),
    ('a move swaps with the window there, and at the end goes to the next monitor', 'open a; open b; open c; ipc subspace -l master_stack; node c -v west; '
     'tiles c 0,0,640,720 b 640,0,640,360 a 640,360,640,360; node c -v east; tiles a 0,0,640,720 b 640,0,640,360 c 640,360,640,360; '
     'node c -v east; box a 0 0 640 720; box b 640 0 640 720; box c 1280 0 1280 720'),
    ('a swap, and no window goes beside another one', 'open a; open b; open c; node a -s c; tiles c 0,0,427,720 b 427,0,426,720 a 853,0,427,720; '
     'refused cannot_drop_there node a -D c north; tiles c 0,0,427,720 b 427,0,426,720 a 853,0,427,720'),
    ('a key moves the edge between columns', 'open a; open b; open c; node a -z right 100 0; tiles a 0,0,527,720 b 527,0,326,720 c 853,0,427,720; '
     'node c -z left 40 0; tiles a 0,0,527,720 b 527,0,366,720 c 893,0,387,720; refused no_tiled_split node a -z left 50 0; '
     'refused no_tiled_split node a -z bottom 0 50; node a -z right 2000 0; tiles a 0,0,765,720 b 765,0,128,720 c 893,0,387,720; '
     'node a -B; tiles a 0,0,427,720 b 427,0,426,720 c 853,0,427,720'),
    ('the edge of the first window is that of the whole stack', 'open a; open b; open c; open d; ipc subspace -l master_stack; node a -z right -140 0; '
     'tiles a 0,0,500,720 b 500,0,780,240 c 500,240,780,240 d 500,480,780,240; node c -z left 100 0; node c -z bottom 0 60; '
     'tiles a 0,0,600,720 b 600,0,680,240 c 600,240,680,300 d 600,540,680,180; ipc subspace -l tree; ipc subspace -l master_stack; '
     'tiles a 0,0,600,720 b 600,0,680,240 c 600,240,680,300 d 600,540,680,180'),
    ('an edge that the function does not move stays, and the tree does not show', 'open a; open b; ipc subspace -l counts; '
     'node a -z right 50 0; tiles a 0,0,200,720 b 200,0,200,720; layout counts'),
    ('a share belongs to the place', 'open a; open b; node a -z right 100 0; node a -s b; tiles b 0,0,740,720 a 740,0,540,720'),
    ('fullscreen and floating', 'open a; open b; open c; node b -t fullscreen; box b 0 0 1280 720; box a 0 0 427 720; node b -t tiled; '
     'tiles a 0,0,427,720 b 427,0,426,720 c 853,0,427,720; node b -t floating; tiles a 0,0,640,720 c 640,0,640,720; node b -t tiled; '
     'tiles a 0,0,427,720 b 427,0,426,720 c 853,0,427,720'),
    ('pseudo tiled in the middle of its box', 'open a; open b; node b -t floating; size b 320 200; node b -t pseudo_tiled; box b 800 260 320 200; box a 0 0 640 720'),
    ('gaps', 'ipc config outer_gap 20; ipc config inner_gap 10; open a; open b; tiles a 20,20,615,680 b 645,20,615,680'),
    ('a window that has no room floats', 'ipc config layout.min_window_width 500; open a; open b; open c; is_ c kind floating; '
     'tiles a 0,0,640,720 b 640,0,640,720'),
    ('to another workspace, which has its own shares', 'open a; open b; open c; node a -z right 100 0; node a -w two; tiles b 0,0,790,720 c 790,0,490,720; '
     'ipc subspace -f two; tiles a 0,0,1280,720; node a -w one; ipc subspace -f one; tiles b 0,0,527,720 c 527,0,326,720 a 853,0,427,720'),
    ('a swap of subspaces', 'open a; open b; ipc subspace -f two; ipc subspace -l master_stack; open c; ipc subspace one -s two; layout master_stack; '
     'tiles a 0,0,640,720 b 640,0,640,720; ipc subspace -f one; layout even_columns; tiles c 0,0,1280,720'),
    ('a function runs once for each change', 'open a; open b; ipc subspace -l counts; count; node a -f; node b -f; ipc subspace -f two; ipc subspace -f one; '
     'ipc query -T; ran 0; node a -s b; ran 1; open c; ran 1; node c -t fullscreen; node c -t tiled; ran 0'),
    ('commands inside a call of Lua', 'open a; open b; ipc lua twice; tiles b 0,0,640,720 a 640,0,640,720'),
    ('no such layout', 'refused no_layout_`rows\' subspace -l rows; refused no_layout config layout.default rows; layout even_columns'.replace('`', "'")),
    ('no answer shows the tree, and the window opens', 'ipc subspace -l not_three; open a; open b; tiles a 0,0,1280,100 b 0,100,1280,100; '
     'open c; is_ c kind tiled; filled; open d; tiles a 0,0,1280,100 b 0,100,1280,100 c 0,200,1280,100 d 0,300,1280,100'),
    ('the monitor goes and comes back', 'open a; open b; node a -z right 100 0; monitors SIGHUP 1; monitors SIGUSR2 2; ipc subspace -f one; '
     'tiles a 0,0,740,720 b 740,0,540,720'),
]
POINTER = [
    ('a drag of an edge', 'open a; open b; open c; hand: modifiers 64; move 400 300; press 273; move 500 300; tiles a 0,0,527,720 b 527,0,326,720 c 853,0,427,720; '
     'move 380 300; release 273; hand: modifiers 0; tiles a 0,0,407,720 b 407,0,446,720 c 853,0,427,720'),
    ('a drag of the stack', 'open a; open b; open c; ipc subspace -l master_stack; hand: modifiers 64; move 700 200; press 273; move 800 200; '
     'tiles a 0,0,740,720 b 740,0,540,360 c 740,360,540,360; release 273; hand: modifiers 0'),
    ('a drag that the function does not follow', 'open a; open b; ipc subspace -l counts; hand: modifiers 64; move 190 300; press 273; move 250 300; '
     'move 600 300; move 191 300; release 273; hand: modifiers 0; tiles a 0,0,200,720 b 200,0,200,720'),
    ('each part of a window is a swap', 'open a; open b; open c; hand: modifiers 64; move 100 300; press; move 200 300; move 1270 300; release; hand: modifiers 0; '
     'tiles c 0,0,427,720 b 427,0,426,720 a 853,0,427,720'),
]
# What is wrong, what the function returns or does, and what the error says. The windows are a and b.
BAD = [
    ('nothing', '', 'it returned a nil, not a list of boxes'),
    ('an error', 'error("boom")', 'boom'),
    ('too few', 'return {area}', 'it returned 1 boxes for 2 windows'),
    ('a box without a side', 'return {{x = 0, y = 0, width = 9}, area}', 'height of box 1 is a nil, not a number'),
    ('no box', 'return {5, area}', 'box 1 is a number, not a table'),
    ('outside', 'return {{x = -9, y = 0, width = 600, height = 720}, {x = 600, y = 0, width = 600, height = 720}}', 'box 1 is not inside the area of 1280x720'),
    ('no number', 'return {{x = 0/0, y = 0, width = 600, height = 720}, area}', 'box 1 is not inside the area'),
    ('over each other', 'return {area, area}', 'boxes 1 and 2 overlap'),
    ('empty', 'return {{x = 0, y = 0, width = 0, height = 720}, area}', 'box 1 is empty'),
    ('a loop', 'while true do end', 'exceeded 100 ms'),
    ('a command', 'shale.run("node", "-f", "west")', 'shale.run does not work in the function of a layout'),
    ('a line of the config', 'bind("F2", "true")', 'bind() works only while the config loads'),
]


class Layouts(Stage):
    def __init__(self, config=CONFIG):
        super().__init__(config)
        shutil.copytree(ROOT/'contrib/plugins', self.path/'config/shale/plugins')

    def __enter__(self):
        super().__enter__()
        self.start('w', 'pointer')
        self.named['hand'] = self.hand
        return self

    def open(self, name):
        self.named['w']('open', name)
        self.wait(lambda: name in self.windows(), name)

    def close(self, name):
        self.named['w']('close', name)
        self.wait(lambda: name not in self.windows(), f'the end of {name}')

    def shape(self):
        windows = [(name, w['box']) for name, w in self.windows().items() if w['kind'] == 'tiled' and w['subspace']['id'] == self.stream.focus['subspace']]
        return [f'{name} {",".join(map(str, box.values()))}' for name, box in sorted(windows, key=lambda item: (item[1]['x'], item[1]['y'], item[0]))]

    def tiles(self, *want):
        self.until(lambda: ' '.join(self.shape()) == ' '.join(want), lambda: f'{" ".join(want)}, not {" ".join(self.shape())}')

    def filled(self):
        boxes = [w['box'] for w in self.windows().values()]
        assert sum(box['width'] * box['height'] for box in boxes) == 1280 * 720, boxes

    def layout(self, want):
        got = next(s['layout'] for s in self.state().subspaces.values() if s['id'] == self.state().focus['subspace'])
        assert got == want, f'the layout is {got}, not {want}'

    def focus(self, name):
        self.wait(lambda: str(self.focused()) == name, lambda: f'the focus on {name}, not on {self.focused()}')

    def refused(self, why, *command):
        """The error has these words, with a _ for each space."""
        ids = {name: w['id'] for name, w in self.windows().items()}
        try:
            got = self.ipc(*(ids.get(word, word) for word in command))
        except Failed as error:
            assert why in str(error).replace(' ', '_'), f'{error}, not {why}'
            return
        raise AssertionError(f'{command} is not refused: {got}')

    def size(self, name, width, height):
        now = self.windows()[name]['box']
        self.node(name, '-z', 'right', int(width) - now['width'], 0)
        self.node(name, '-z', 'bottom', 0, int(height) - now['height'])

    def count(self):
        self.calls = int(self.ipc('lua', 'calls'))

    def ran(self, times):
        was = self.calls
        self.count()
        assert self.calls - was == int(times), f'the function ran {self.calls - was} times, not {times}'

    def reload(self, config):
        (self.path/'config/shale/init.lua').write_text('config("animation.profile", "none")\nconfig{border_width = 0, outer_gap = 0}\n' + config)
        self.signal(signal.SIGUSR1)

    def reset(self):
        for name in self.windows():
            self.close(name)
        for space in 'side', 'two', 'one':
            self.do(f'ipc subspace -f {space}; ipc subspace -l counts; ipc subspace -l even_columns')


def table(stage, rows):
    wrong = []
    for what, steps in rows:
        try:
            stage.do(steps)
        except AssertionError as error:
            wrong.append(f'{what}: {error}')
        except Exception as error:
            error.add_note(f'in the row: {what}')
            raise
        stage.do('ipc config outer_gap 0; ipc config inner_gap 0; ipc config layout.min_window_width 80')
        stage.reset()
    wrong += stage.config_errors() if rows is POINTER else []
    assert not wrong, '\n'.join(wrong)


def errors(stage):
    """Each bad answer is one error of the config, however often it comes, and the tree shows. The windows stay in order."""
    wrong = []
    stage.do('open a; open b')
    for what, body, error in BAD:
        stage.reload(CONFIG.replace('"even_columns"}', '"bad"}') + f'layout("bad", function(area, windows) {body} end)\n')
        stage.do('open c; close c; node a -s b; node a -s b')
        got = stage.config_errors()
        if len(got) != 1 or error not in got[0] or "layout('bad')" not in got[0]:
            wrong.append(f'{what}: the errors are {got}')
        shape = ' '.join(stage.shape())
        if shape != 'a 0,0,640,720 b 640,0,640,720':
            wrong.append(f'{what}: the windows are {shape}')
    for line, error in (('config("layout.default", "none")', "layout.default: 'none' is not"), ('layout("columns", print)', 'shale has this word already'),
                        ('layout("even_columns", print)', 'there is one with this name already')):
        stage.reload(CONFIG.replace('["layout.default"] = "even_columns"', '') + line + '\n')
        got = stage.config_errors()
        if len(got) != 1 or error not in got[0]:
            wrong.append(f'{line}: the errors are {got}')
        stage.layout('tree')
    assert not wrong, '\n'.join(wrong)


def reload(stage):
    """A reload keeps the order and the shares, and shows what the new function says. Without the function the tree shows."""
    stage.do('open a; open b; open c; node a -s c; node c -z right 100 0; tiles c 0,0,527,720 b 527,0,326,720 a 853,0,427,720')
    stage.reload(CONFIG)
    stage.do('tiles c 0,0,527,720 b 527,0,326,720 a 853,0,427,720')
    rows = '''layout("even_columns", function(area, windows) local boxes = {}
        for i in ipairs(windows) do boxes[i] = {x = 0, y = (i - 1) * 200, width = 300, height = 200} end return boxes end)\n'''
    stage.reload(CONFIG.replace('plugin("even_columns")', '') + rows)
    stage.do('tiles c 0,0,300,200 b 0,200,300,200 a 0,400,300,200; layout even_columns')
    stage.reload(CONFIG.replace('"even_columns"}', '"master_stack"}'))
    stage.do('layout master_stack; tiles c 0,0,640,720 b 640,0,640,360 a 640,360,640,360; ipc subspace -l counts')
    stage.reload('workspace("one", {"HEADLESS-1"})\n')
    stage.do('layout tree; filled; is_ a kind tiled')
    assert not stage.config_errors(), stage.config_errors()


with Layouts() as stage:
    {'commands': lambda: table(stage, COMMANDS), 'pointer': lambda: table(stage, POINTER), 'errors': lambda: errors(stage),
     'reload': lambda: reload(stage)}[sys.argv[1]]()
