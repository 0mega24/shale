#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""The palettes, menus and games of X11 programs: what the monitor shows of them, to the pixel, and where a click arrives."""
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, pixels_of, write_cursor_theme  # noqa: E402
from stage import Stage  # noqa: E402

PALETTE, MENU = 200 * 150, 320 * 240
# Above the 4096 bytes of a Wayland message: shale cuts the copy for the list of the windows, or no client can connect.
TITLE = ''.join(map(chr, range(1, 32))) + '"q\\b' + 'x' * 5000
CLICK, KEY = 'press; release', 'key 30'
# Before a window goes away from under the pointer: Xwayland gives a click to what is there when it reads it
HEARD = 'heard x release T'
# P is a program with the palette T, both green on nothing; x and y are X11 clients. A row goes on from the one before.
ROWS = [
    # The first and the last pixel find a rounded clip or an old place of the content, which a picture alone can miss
    ('a palette without a border',
     f'x: open P; x: color P 0000ff; node P -t floating; x: open T bare fixed child P; x: color T 00ff00; x: box T 80 90 200 150; x_box T 80 90 200 150; '
     f'move 600 700; green {PALETTE}; frame T 0; forget; move 80 90; {CLICK}; move 279 239; {CLICK}', {'x': 'press T 0 0; release T 0 0; press T 199 149; release T 199 149'}),
    # shale-bf9.16. Until Xwayland sets the cursor shale shows its own; the click comes after that.
    ('the cursor of the root window', f'ipc config cursor.theme squares; move 600 700; move 100 100; {CLICK}; green {PALETTE - 24 * 24}; '
     f'ipc config cursor.size 48; move 600 700; move 100 100; {CLICK}; green {PALETTE - 48 * 48}; move 600 700', {'x': '; '.join(['press T 20 10; release T 20 10'] * 2)}),
    ('its program has the focus and a new size', f'x: box P 0 0 1000 600; node P -f; content P 1000 600; green {PALETTE}', {'x': 'unfocus T; focus P'}),
    ('a long title', f'title P; green {PALETTE}', {}),
    ('it stays as large when its program asks for less', 'x: box T 90 95 119 34; x_box T 90 95 200 150; x: box T 80 90 119 34; x_box T 80 90 200 150', {}),
    ('a rule goes before the hints of the program',
     f"ipc rule -a * border=on; frame T 2; x_box T 80 90 200 150; ipc rule -r all; frame T 0; x_box T 80 90 200 150; green {PALETTE}", {}),
    ('it asks for the focus, as the program in front', 'x: activate T; is_ T focused True; x: activate T; flags T', {'x': 'unfocus P; focus T'}),
    # shale-bf9.43: the root window has no place left of 0,0, so shale moves the layout for Xwayland only
    ('a monitor left of 0,0', f'ipc monitor HEADLESS-1 --pos 0,0; ipc monitor HEADLESS-2 --pos -1280,0; measure; x_box T 1360 90 200 150; is_box T 80 90; to T 10 10; {CLICK}; '
     f'{HEARD} 10 10; node T -v -1280 0; x_box T 80 90 200 150; to T 10 10; {CLICK}', {'x': '; '.join(['press T 10 10; release T 10 10'] * 2)}),
    ('the monitor goes back', f'node T -v 1280 0; ipc monitor HEADLESS-2 --pos 1280,0; measure; x_box T 80 90 200 150; to T 10 10; {CLICK}',
     {'x': 'press T 10 10; release T 10 10'}),
    # shale-6hj: without a new enter wlroots drops the motion, and Xwayland clicks at the old place
    ('the pointer follows it to the same point', f'to T 10 10; node T -v 1280 0; x_box T 1360 90 200 150; to T 10 10; {CLICK}; {HEARD} 10 10; node T -v -1280 0; x_box T 80 90 200 150',
     {'x': 'press T 10 10; release T 10 10'}),
    ('it moves and still has the pointer', f'to T 50 60; node T -v 20 0; x_box T 100 90 200 150; to T 50 60; {CLICK}; {HEARD} 50 60; node T -v -20 0; x_box T 80 90 200 150',
     {'x': 'press T 50 60; release T 50 60'}),
    ('it goes under the still pointer', f'move 1150 300; x: box T 1090 245 200 150; x_box T 1090 245 200 150; {CLICK}; {HEARD} 60 55; x: box T 80 90 200 150; x_box T 80 90 200 150',
     {'x': 'press T 60 55; release T 60 55'}),
    # The press would go to P if it is above T only for a moment
    ('a click does not raise its program', f'x: listen order; to T 10 10; {CLICK}; never_above P T', {'x': 'press T 10 10; release T 10 10'}),
    ('a scratchpad window without a border fills its box', 'node P -f; ipc scratchpad move probe; edges P 2; ipc rule -a P border=off; '
     'ipc scratchpad hide probe; ipc scratchpad toggle probe; edges P 0; ipc rule -r all; x: close T; x: close P', None),

    # It lies on both monitors. The place of the release says that the menu has the pointer all the time.
    ('a menu that takes the keyboard', f'ipc rule -a V focus=true; menu y V utility; y: color V 00ff00; y: box V 1200 50 320 240; green {MENU}; listed 0; forget; {KEY}; '
     f'move 1230 80; press; green {MENU - 48 * 48}; move 1330 160; release; move 600 700; green {MENU}',
     {'y': 'key V 30 1; key V 30 0; press V 30 30; release V 130 110'}),
    ('a menu of Wine, which takes no keyboard', f'y: close V; ipc rule -r all; y: open O; y: color O 0000ff; is_ O focused True; menu y V still child O; y: color V 00ff00; '
     f'y: box V 1200 50 320 240; green {MENU}; listed 1; forget; {KEY}; move 1230 80; press; green {MENU - 48 * 48}; move 1330 160; release; move 600 700; green {MENU}',
     {'y': 'key O 30 1; key O 30 0; press V 30 30; release V 130 110'}),
    # Wine shows a menu again with the same id while Xwayland replaces its surface
    ('it goes and comes', '; '.join([f'y: unmap V; menu y V; green {MENU}'] * 12) + f'; {KEY}; y: unmap V; green 0', {'y': 'key O 30 1; key O 30 0'}),
    # As in Wine: the menu comes with the press on its bar, and the release must not take the keyboard from the program
    ('it opens while the button is down', f'move 1000 600; press; menu y V; release; move 600 700; green {MENU}; is_ O focused True; {KEY}; y: unmap V; green 0',
     {'y': 'press O 998 598; release O 998 598; key O 30 1; key O 30 0'}),
    ('the list of a dialog', f'y: open D fixed child O; menu y L still child D; y: color L 00ff00; y: box L 1200 50 320 240; green {MENU}; is_ D focused True; '
     f'forget; {KEY}; move 1230 80; {CLICK}; is_ D focused True; y: close L; is_ D focused True; move 600 700',
     {'y': 'key D 30 1; key D 30 0; press L 30 30; release L 30 30; closed L'}),
    # shale-bf9.16: a game hides the pointer and moves it to its middle, so Xwayland locks it
    ('a game hides the pointer', 'y: close D; is_ O focused True; menu y V; y: color V 00ff00; y: box V 200 200 320 240; move 300 300; green 74496; y: turn V; '
     f'green {MENU}; move 310 310; green {MENU}; ipc config cursor.size 24; green {MENU}; y: ungrab V; move 300 300; green {MENU - 24 * 24}', None),
]


class Tool(Stage):
    border = 2

    def green(self, count):
        """The two monitors have so many green pixels."""
        got = []

        def counted():
            got[:] = [pixels_of(self.capture(), '00ff00')]
            return got == [int(count)]
        self.until(counted, lambda: f'{count} green pixels, not {got}')

    def in_x(self, name):
        """The box that the X server has for the window."""
        client = self.named['x']
        client('stack')
        boxes = [event.split()[2:] for event in client.events if event.startswith(f'stack {name} ')]
        client.events[:] = [event for event in client.events if not event.startswith('stack ')]
        return [int(n) for box in boxes for n in box]

    def x_box(self, name, *want):
        self.until(lambda: self.in_x(name) == [*map(int, want)], lambda: f'{name} at {want} in X, not {self.in_x(name)}')

    def frame(self, name, width):
        """_NET_FRAME_EXTENTS, by which a program knows its border."""
        want = '= ' + ', '.join([width] * 4)
        self.until(lambda: self.property('x', name, '_NET_FRAME_EXTENTS').strip().endswith(want), f'a frame of {width} of {name}')

    def content(self, name, width, height):
        self.until(lambda: self.root(self.windows()[name]['id'])['content_size'] == {'width': int(width), 'height': int(height)},
                   f'{name} to draw {width}x{height}')

    def edges(self, name, width):
        """The X window fills its box up to a border of this width."""
        width = int(width)

        def fills():
            box, = [w['box'] for w in self.state().windows.values() if w['app_id'] == name]
            return self.in_x(name) == [box['x'] + width, box['y'] + width, box['width'] - 2 * width, box['height'] - 2 * width]
        self.until(fills, lambda: f'{name} to fill its box up to {width}, not {self.in_x(name)}')

    def title(self, name):
        subprocess.run(['xdotool', 'set_window', '--name', TITLE, self.x_id('x', name)], env=self.env, check=True, timeout=HANG)
        self.until(lambda: self.root(self.windows()[name]['id'])['client']['title'] == TITLE, 'the long title')

    def is_box(self, name, x, y):
        box = self.windows()[name]['box']
        assert (box['x'], box['y']) == (int(x), int(y)), box

    def never_above(self, name, below):
        self.settle()
        client = self.named['x']
        assert f'above {name} {below}' not in client.events, client.events
        client.events[:] = [event for event in client.events if not event.startswith('above ')]

    def listed(self, count):
        """--perf counts each window once, and a menu is none."""
        counted = [id for id, _ in self.query('--perf')['windows'].items()]
        assert sorted(counted) == sorted(str(w['id']) for w in self.state().listed()) and len(counted) == int(count), counted


with Tool('config("corner.radius", 0)\nconfig("shadow.enabled", true)\n') as stage:
    write_cursor_theme(stage.path/'data/icons/squares/cursors', (24, 48))
    stage.x11_display()
    for client in 'x', 'y':
        stage.start(client, program='X11_TEST_CLIENT_BIN')
    for what, steps, want in ROWS:
        try:
            stage.do(steps)
        except AssertionError as error:
            raise AssertionError(f'{what}: {error}') from error
        if want is None:
            stage.forget()
        else:
            stage.expect(what, **want)
