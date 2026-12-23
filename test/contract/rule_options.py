#!/usr/bin/env python3
"""What a rule does to a window that opens, one table for each option (shale-t26a.5)."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import Stage  # noqa: E402
from stream import Stream  # noqa: E402

# The window, its rule and its box on a screen of 1280x720 that has a bar of 40 at the top
PLACES = [
    ('a size in px', 'w', 'state=floating size=640x400', (320, 180, 640, 400)),
    ('a size in %', 'w', 'state=floating size=50%x25%', (320, 295, 640, 170)),
    ('px and %', 'w', 'state=floating size=320x100%', (480, 40, 320, 680)),
    ('a size larger than the screen', 'w', 'state=floating size=9000x200', (0, 280, 1280, 200)),
    ('an X11 window', 'x', 'state=floating size=640x400', (320, 180, 640, 400)),
    ('a window of one fixed size', 'w fixed', 'size=640x400', (540, 305, 200, 150)),
    ('a dialog', 'w dialog main', 'size=640x400', (320, 180, 640, 400)),
    ('a tiled window', 'w', 'size=640x400', (640, 40, 640, 680)),
    ('a scratchpad', 'w', 'state=scratch size=640x400', (320, 180, 640, 400)),
]


def rule(stage, *words):
    stage.ipc('rule', '-r', 'all')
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
        stream.do('query', '-D')
        assert box(name) == want, f'{what}: {box(name)}, not {want}'
        stage.named[name]('close', name)
        stream.until(lambda _: not box(name))
    # A window that floats later, or shows later that it is a dialog
    rule(stage, 'w', 'size=640x400')
    for floats in ('node w -t floating', 'w: parent w main'):
        stage.do(f'w: open w; {floats}; rest')
        stream.do('query', '-D')
        assert box('w') == (320, 180, 640, 400), f'{floats}: {box("w")}'
        stage.do('w: close w')


with Stage() as stage:
    stage.x11_display()
    stage.start('w')('open', 'main')
    stage.start('x', program='X11_TEST_CLIENT_BIN')
    stage.start('bar')('layer', 'bar', 'top', '40')
    places(stage)
