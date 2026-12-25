#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""What a rule does to a window that opens, one table for each option (shale-t26a.5)."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import Stage  # noqa: E402
from stream import Stream  # noqa: E402

# The window, its rule and its box on a monitor of 1280x720 that has a bar of 40 at the top
PLACES = [
    ('a size in px', 'w', 'state=floating size=640x400', (320, 180, 640, 400)),
    ('a size in %', 'w', 'state=floating size=50%x25%', (320, 295, 640, 170)),
    ('px and %', 'w', 'state=floating size=320x100%', (480, 40, 320, 680)),
    ('a size larger than the monitor', 'w', 'state=floating size=9000x200', (0, 280, 1280, 200)),
    ('an X11 window', 'x', 'state=floating size=640x400', (320, 180, 640, 400)),
    ('a sticky window', 'w', 'sticky=on size=640x400', (320, 180, 640, 400)),
    ('a window of one fixed size', 'w fixed', 'size=640x400', (540, 305, 200, 150)),
    ('a dialog', 'w child main', 'size=640x400', (320, 180, 640, 400)),
    ('a tiled window', 'w', 'size=640x400', (640, 40, 640, 680)),
    ('a scratchpad', 'w', 'state=scratch size=640x400', (320, 180, 640, 400)),
    ('a position from the left and top', 'w', 'state=floating size=640x400 position=20,30', (20, 70, 640, 400)),
    ('from the right and bottom', 'w', 'state=floating size=640x400 position=-20,-30', (620, 290, 640, 400)),
    ('in %', 'w', 'state=floating size=640x400 position=50%,100%', (320, 320, 640, 400)),
    ('in the middle', 'w', 'state=floating size=640x400 position=50%,50%', (320, 180, 640, 400)),
    ('outside of the monitor', 'w', 'state=floating size=640x400 position=5000,-5000', (640, 40, 640, 400)),
    ('without a size', 'w', 'state=floating position=0,0', (0, 40, 640, 408)),
    ('of an X11 window', 'x', 'state=floating size=640x400 position=0,100%', (0, 320, 640, 400)),
    ('of a window of one fixed size', 'w fixed', 'position=100%,0', (1080, 40, 200, 150)),
    ('of a dialog', 'w child main', 'size=640x400 position=0,0', (0, 40, 640, 400)),
    ('of a tiled window', 'w', 'position=0,0', (640, 40, 640, 680)),
    ('of a scratchpad', 'w', 'state=scratch size=1280x200 position=0,0', (0, 40, 1280, 200)),
]

# The rule, and steps with what follows: is the session held awake. b has no rule.
IDLES = [
    ('no rule', '', [('w: open w; w: inhibit w', True), ('node w -w away', False)]),
    ('off', 'w idle_inhibit=off', [('w: open w; w: inhibit w', False), ('ipc rule -r all', True)]),
    ('visible', 'w idle_inhibit=visible', [
        ('w: open w; node b -f', True), ('node w -w away', False), ('ipc subspace -f HEADLESS-1/away', True),
        ('ipc subspace -f HEADLESS-1/home', False), ('node w -w home', True), ('ipc rule -r all', False),
        ('ipc rule -a w idle_inhibit=visible', True), ('b: lock; heard b locked', False), ('b: unlock', True), ('w: close w', False)]),
    ('visible, X11', 'x idle_inhibit=visible', [('x: open x', True), ('x: unmap x', False)]),
    ('visible, scratchpad', 'w idle_inhibit=visible', [
        ('w: open w; ipc scratchpad move pad', False), ('ipc scratchpad toggle pad', True), ('ipc scratchpad hide pad', False),
        ('ipc scratchpad toggle pad; w: close w', False)]),
    ('focus', 'w idle_inhibit=focus', [('w: open w; node w -f', True), ('node b -f', False), ('node w -f', True)]),
    ('fullscreen', 'w idle_inhibit=fullscreen', [
        ('w: open w; node w -f', False), ('node w -t fullscreen', True), ('node w -w away', False),
        ('ipc subspace -f HEADLESS-1/away', True), ('node w -t tiled', False)]),
]

# Steps after which another window has the focus, the window that then asks for it, and what it gets with each rule.
ASKS = [
    ('w: open w; node b -f; w: activate w', 'w', {'': 'urgent', 'focus': 'focused', 'urgent': 'urgent', 'off': ''}),
    ('x: open x; node b -f; x: activate x', 'x', {'': 'urgent', 'focus': 'focused', 'urgent': 'urgent', 'off': ''}),
    # After a press in another window of the same client
    ('w: open w; node main -f; to main 9 9; press; release; w: activate w press', 'w',
     {'': 'focused', 'urgent': 'urgent', 'off': ''}),
    # On a hidden subspace
    ('w: open w; node w -w away; w: activate w', 'w', {'': 'urgent', 'focus': 'focused', 'urgent': 'urgent', 'off': ''}),
    # Before it is on the monitor, where a new window gets no focus
    ('w: open w; w: unmap w; ipc rule -a w workspace=other; w: activate w; w: open w', 'w',
     {'': 'urgent', 'focus': 'focused', 'urgent': 'urgent', 'off': ''}),
    # What locks the session keeps the keyboard
    ('w: open w; node b -f; b: lock; heard b locked; w: activate w; settle; b: unlock', 'w',
     {'focus': 'urgent', 'off': ''}),
]


def rule(stage, *words):
    stage.ipc('rule', '-r', 'all')
    if words:
        stage.ipc('rule', '-a', *words)


def places(stage):
    stream = Stream(stage)

    def box(name):
        return next((tuple(w['box'][k] for k in ('x', 'y', 'width', 'height'))
                     for w in stream.windows.values() if w['app_id'] == name), None)

    stream.apply()
    for what, window, options, want in PLACES:
        name, *more = window.split()
        rule(stage, name, *options.split())
        stage.named[name]('open', name, *more)
        stream.until(lambda _: box(name))
        stage.rest()
        stream.do('query', '-T')
        assert box(name) == want, f'{what}: {box(name)}, not {want}'
        stage.named[name]('close', name)
        stream.until(lambda _: not box(name))
    # A window that floats later, or shows later that it is a dialog
    rule(stage, 'w', 'size=640x400')
    for floats in ('node w -t floating', 'w: parent w main'):
        stage.do(f'w: open w; {floats}; rest')
        stream.do('query', '-T')
        assert box('w') == (320, 180, 640, 400), f'{floats}: {box("w")}'
        stage.do('w: close w')


def idles(stage):
    def held():
        said = [line for line in stage.log.read_text(errors='replace').splitlines() if 'idle inhibition: ' in line]
        return bool(said) and said[-1].endswith(' active')

    stage.start('b')('open', 'b')
    for what, options, steps in IDLES:
        stage.ipc('subspace', '-f', 'HEADLESS-1/home')
        rule(stage, *options.split())
        for step, want in steps:
            stage.do(step)
            stage.settle()
            assert held() == want, f'{what}: {step}: the session is {"held" if held() else "not held"}'
        for name in 'wx':
            if name in stage.windows():
                stage.do(f'{name}: close {name}')
        stage.wait(lambda: not {'w', 'x'} & set(stage.windows()), 'the windows to close')
    stage.do('b: close b')


def asks(stage):
    stream = Stream(stage)
    stream.apply()
    stage.start('b')('open', 'b')
    for steps, name, results in ASKS:
        for value, want in results.items():
            stage.ipc('subspace', '-f', 'HEADLESS-1/home')
            rule(stage, *([name, f'activation={value}'] if value else []))
            stage.named['b'].events.clear()
            stage.do(steps)
            stage.settle()
            stream.do('query', '-T')
            window = next(w for w in stream.windows.values() if w['app_id'] == name)
            got = ' '.join(['focused'] * (stream.focus['window'] == window['id']) + ['urgent'] * ('urgent' in window['flags']))
            assert got == want, f'activation={value}: {steps}: {got or "nothing"}'
            stage.do(f'{name}: close {name}')
            stage.wait(lambda: name not in stage.windows(), 'the window to close')
    stage.do('b: close b')


LINES = 'workspace("home", {"HEADLESS-1"}) workspace("away", {"HEADLESS-1"}) workspace("other", {"HEADLESS-2"})\n'
with Stage(LINES, args=['-d']) as stage:  # the debug log says when the session is held
    stage.x11_display()
    stage.start('w', 'pointer')('open', 'main')
    stage.start('x', program='X11_TEST_CLIENT_BIN')
    stage.start('bar')('layer', 'bar', 'top', '40')
    places(stage)
    idles(stage)
    asks(stage)
