#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Each event of a device reaches the window that the user means, at the right place, and no other.

input.py TABLE. A row is a name, steps (Stage.do) and what each client gets; a client without an entry
gets nothing. The events are those of test/clients/wayland_input.c without the name of the client."""
import itertools
import json
import re
import signal
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, Failed, changed, share  # noqa: E402
from stage import FAKES, Stage  # noqa: E402
from stream import Stream  # noqa: E402

HOME = (1290, 470)  # on the second monitor, beside its window
BLACK, GREY, WHITE = '000000', '808080', 'ffffff'


def run(stage, rows):
    """The rows go on from each other. No events to expect (None): it only prepares the next row."""
    for what, steps, want in rows:
        stage.do(steps)
        if want is None:
            stage.rest()
            stage.forget()
        else:
            stage.expect(what, **want)


# --- targets: each device on each kind of window
def pointer(stage, place, name, at):
    stage.move(*place)
    stage.press()
    stage.release()
    if name is None:  # X11: the press only, and it can wait for the order of X
        return f'press {at}; release {at}'
    stage.move(*HOME)
    return f'enter{name} {at}; press{name}; release{name}; leave{name}'


def touch(stage, place, name, at):
    monitor = 'HEADLESS-1' if place[0] < 1280 else 'HEADLESS-2'
    box = next(m['box'] for m in stage.state().monitors.values() if m['connector'] == monitor)
    x, y = (place[0] - box['x']) / box['width'], (place[1] - box['y']) / box['height']
    stage.fake('panel', monitor)
    stage.fake('touch down', 7, x, y)
    stage.fake('touch up', 7)
    return f'down{name or ""} 7 {at}; up{name or ""} 7'


def hold_pen(stage, place, *steps):
    for step in steps:
        stage.fake('pen', step, place[0] / stage.width, place[1] / stage.height)


def pen(stage, place, name, at):
    hold_pen(stage, place, 'in', 'down', 'up', 'out')
    name, moved = name or '', f'pen-motion{name or ""} {at}; '
    return f'pen-in{name}; {moved}{moved}pen-down{name}; {moved}pen-up{name}; pen-out{name}'


DEVICES = [pointer, touch, pen] if FAKES else [pointer]
LISTEN = ('pointer', 'touch', 'pen')
WORKSPACES = ''.join(f'workspace("{name}", {{"{monitor}"}})\n' for monitor, names in
                     (('HEADLESS-1', 'home away empty unseen'), ('HEADLESS-2', 'side reuse void')) for name in names.split())


def targets():
    with Stage() as stage:
        stage.x11_display()
        stage.ipc('monitor', 'HEADLESS-2', '--scale', '1.5')
        stage.measure()
        stage.move(*HOME)
        stage.ipc('monitor', 'HEADLESS-2', '-f')
        stage.open('scaled', *LISTEN, fixed=True)
        stage.ipc('monitor', 'HEADLESS-1', '-f')
        stage.open('a', *LISTEN)
        stage.open('b', *LISTEN)
        stage.start('bar', *LISTEN)('layer', 'bar', 'top', '32')
        stage.open('float', *LISTEN, fixed=True)
        stage.open('x', program='X11_TEST_CLIENT_BIN', fixed=True)
        stage.node('x', '-v', '300', '200')
        stage.named['a']('popup', 'menu', 'a', '500', '20', '300', '100')
        a, b, over = stage.at('a'), stage.at('b'), stage.at('float')
        assert a[0] < b[0] < over[0] + 200, 'the float is not over both'
        # The client, the place, the name of a popup, the place in the window
        rows = [('a', a, '', '10 10'), ('b', b, '', '10 10'), ('b', stage.at('b', 639, 687), '', '639 687'),
                ('float', over, '', '10 10'), ('a', (over[0] - 11, over[1]), '', None),
                ('a', stage.at('a', 700, 30), ' menu', '200 10'), ('bar', (700, 31), '', '700 31'),
                ('b', (700, 32), '', None), ('scaled', stage.at('scaled', 199, 149), '', '199 149'),
                ('scaled', stage.at('scaled', 101, 77), '', '101 77'), ('x', stage.at('x'), None, '10 10')]
        for client, place, name, at in rows:
            if client in ('a', 'x'):  # X11 gets the focus and the click on two ways
                stage.node(client, '-f')
                stage.forget()
            if at is None:  # beside what covers it
                box = stage.windows()[client]['box']
                at = f'{place[0] - box["x"]} {place[1] - box["y"]}'
            for device in DEVICES if client != 'x' else [pointer]:
                want = device(stage, place, name, at)
                stage.expect(f'{device.__name__} on {client}{name or ""} at {place}', **{client: want})
        stage.node('a', '-f')
        for device in DEVICES:
            stage.do('ipc overview open')
            stage.forget()
            # A click beside the cards closes it, and only then the pointer is in the window
            if device is pen:
                hold_pen(stage, a, 'in', 'down')
            else:
                device(stage, a, None, '')
            stage.expect(f'{device.__name__} beside the cards of the overview', a='enter 10 10')
            if device is pen:
                hold_pen(stage, a, 'up', 'out')
                stage.expect('the pen is in the window then', a='pen-in; pen-motion 10 10; pen-out')
            stage.move(*HOME)
            stage.do('ipc overview close')
        stage.forget()
        # A monitor that turns, and one that a fullscreen window fills.
        stage.node('b', '-t', 'fullscreen', '-f')
        stage.forget()  # until it draws its new size, the others still show beside it
        for device in DEVICES:
            stage.expect(f'{device.__name__} on a fullscreen window', b=device(stage, (100, 50), '', '100 50'))


# --- moves: the window under a still pointer changes, and the next click has the right place
MOVES = [
    ('ratio', (700, 100), 'node a -r 0.6'),
    ('ratio back', (700, 100), 'node a -r 0.5'),
    ('tiled resize', (600, 100), 'node a -z right -100 0'),
    ('circulate', (900, 500), 'node a -C forward'),
    ('circulate back', (900, 500), 'node a -C backward'),
    ('flip', (300, 100), 'node a -F vertical'),
    ('flip back', (300, 100), 'node a -F vertical'),
    ('swap', (300, 100), 'node a -s c'),
    ('swap back', (300, 100), 'node c -s a'),
    ('gap', (300, 100), 'ipc config outer_gap 40'),
    ('no gap', (300, 100), 'ipc config outer_gap 0'),
    ('floating', (900, 500), 'node c -t floating'),
    ('floating move', (900, 500), 'node c -v 30 20'),
    ('floating resize', (900, 500), 'node c -z left -50 0'),
    ('tiled', (900, 500), 'node c -t tiled'),
    ('fullscreen', (900, 500), 'node c -t fullscreen'),
    ('end of fullscreen', (900, 500), 'node c -t tiled'),
    ('close', (900, 500), 'node c -c'),
]


def window_at(stage, x, y):
    """The top window of the model at a place, and the place in it."""
    windows = stage.windows()
    for state in ('fullscreen', 'floating', 'tiled'):
        for name, w in windows.items():
            box = w['box']
            left, top = x - box['x'], y - box['y']
            if w['visible'] and w['kind'] == state and 0 <= left < box['width'] and 0 <= top < box['height']:
                return name, left - box['width'] % 8 // 2, top  # the client draws in steps of 8, in the middle
    return None


def told(before, news):
    """The window with the pointer, and where in it. For a moment two of them: clients have no order between them."""
    inside = {before[0]: before} if before else {}
    for name, client in news.items():
        for event in client.events:
            kind, *rest = event.split()
            if kind in ('enter', 'motion'):
                inside[name] = (rest[0], *map(float, rest[1:]))
            elif kind in ('leave', 'closed'):
                inside.pop(name, None)
    return list(inside.values())


def moves():
    with Stage(WORKSPACES + 'config("focus_follows_pointer", true)\nanimation("moving", {geometry = {duration_ms = 100}})\n',
               WLR_HEADLESS_OUTPUTS='1') as stage:
        for profile in ('none', 'moving'):
            stage.ipc('config', 'animation.profile', 'none')
            for name in 'abc':
                stage.open(name, 'pointer')
            stage.ipc('config', 'animation.profile', profile)
            stage.move(*HOME)
            stage.forget()
            now = None
            for what, place, change in MOVES:
                what = f'{what}, animation {profile}'
                right_place = lambda: told(now, stage.named) == [window_at(stage, *place)]  # noqa: E731, B023
                stage.move(*place)
                stage.until(right_place, f'the pointer before: {what}')
                before = now = window_at(stage, *place)
                focused = stage.focused()
                stage.forget()
                stage.do(change)
                stage.until(lambda: window_at(stage, *place) != before and right_place(), what)  # noqa: B023
                now = window_at(stage, *place)
                assert stage.focused() == focused or what.startswith('close'), f'{what}: the focus moved too'
                events = [event.split()[0] for client in stage.named.values() for event in client.events
                          if not event.startswith(('motion', 'closed'))]
                wants = [[]] if now[0] == before[0] else [['enter'], ['enter', 'leave']]
                assert sorted(events) in wants, f'{what}: {events}'
                stage.forget()
                stage.do('press; release')
                stage.expect(f'a click after: {what}', **{now[0]: 'press; release'})
            if profile == 'moving':  # each press and its release come, whatever moves
                stage.do('to a 600 100; forget')
                for i in range(30):
                    stage.do(f'node a -r {0.4 if i % 2 else 0.6}; press; release')
                stage.settle()
                said = {name: [event.split()[0] for event in client.events] for name, client in stage.named.items()}
                presses, releases = ([e.count(what) for e in said.values()] for what in ('press', 'release'))
                assert presses == releases and sum(presses) == 30, f'fast clicks: {presses}, {releases}'
            for name in 'ab':
                stage.named[name]('close', name)


# --- stays: a window that changes under the pointer and keeps it gets no enter and no leave
STAYS = [
    ('wider', 'node w -r 0.8'), ('narrower', 'node w -r 0.3'), ('half', 'node w -r 0.5'),
    ('alone', 'n: close n'),
    ('fullscreen', 'node w -t fullscreen'), ('tiled', 'node w -t tiled'),
    ('beside a new one', 'n: open n; node w -f'),
]


class Bordered(Stage):
    border = 2


def stays():
    with Bordered('config("focused_border_color", "#ff0000")\nanimation("moving", {geometry = {duration_ms = 100}})\n',
                  WLR_HEADLESS_OUTPUTS='1') as stage:
        stage.start('n', 'pointer')
        stage.open('w', 'pointer')
        stage.do('n: open n; node w -f; to w 60 100')

        def arrived():
            """The picture has the edge of the window where it belongs: the animation is over."""
            w = stage.windows()['w']
            box = w['box']
            color = '808080' if w['kind'] == 'fullscreen' else 'ff0000'
            return stage.look('HEADLESS-1', box['x'] + box['width'] - 1, 300, 1, 1) == color
        for held in ('', 'w: lock-pointer w'):
            stage.do(held)
            for profile in ('none', 'moving'):
                stage.ipc('config', 'animation.profile', profile)
                for what, change in STAYS:
                    stage.forget()
                    stage.do(change)
                    stage.rest()
                    stage.until(arrived, f'{what}, animation {profile}')
                    stage.settle()
                    got = [e for e in stage.named['w'].events if not e.startswith('motion')]
                    if what == 'beside a new one' and held:  # the lock goes with the focus, and comes back
                        got = [e for e in got if 'locked' not in e]
                    assert not got, f'{what}, animation {profile}, {held}: {got}'


# --- the rest: a and b on the first monitor, and s, which has the focus, on the second
def three(stage, *listen, b=None):
    stage.move(5, 700)
    for monitor, names in (('HEADLESS-1', 'ab'), ('HEADLESS-2', 's')):
        stage.ipc('monitor', monitor, '-f')
        for name in names:
            stage.open(name, *(b if name == 'b' and b else listen))
    stage.rest()
    stage.forget()


# --- holds: what gets a press keeps the pointer until the last release
HOLDS = [
    ('a hold goes on over a neighbour and another monitor, and the focus stays',
     'to a 50 50; press; to b 60 90; to s 90 80',
     {'a': 'motion 50 50; focus; selection; press; motion 700 90; motion 1370 80',
      's': 'unfocus'}),
    ('the release: the window below gets the pointer without a motion', 'release',
     {'a': 'release; leave', 's': 'enter 90 80'}),
    ('a hold goes on past the left edge', 'press; to b 60 90; release',
     {'a': 'unfocus', 'b': 'enter 60 90', 's': 'focus; selection; press; motion -580 90; release; leave'}),
    ('a second button holds too', 'press; press 273; release; to a 50 50; release 273',
     {'a': 'enter 50 50',
      'b': 'focus; selection; press; press 273; release; motion -590 50; release 273; leave',
      's': 'unfocus'}),
    ('a layer', 'bar: layer bar top 32', None),
    ('a hold on a layer', 'move 100 10; press; to a 50 50; release',
     {'a': 'leave; enter 50 50', 'bar': 'enter 100 10; press; motion 50 82; release; leave'}),
    ('a hold on the popup of a layer', 'bar: popup tip bar 292 8 100 60; move 300 16; press; to a 50 50; release',
     {'a': 'leave; enter 50 50',
      'bar': 'mapped tip; enter tip 8 8; press tip; motion tip -242 74; release tip; leave tip'}),
    ('the layer goes', 'bar: close bar', None),
    ('the pressed window unmaps: the next motion enters what is there',
     'to b 5 5; press; b: unmap b; to s 90 80; release',
     {'a': 'leave; focus; selection', 'b': 'enter 5 5; press; unfocus; leave', 's': 'enter 90 80'}),
    ('it comes back', 'b: open b; to b 5 5', None),
    ('the pressed window closes', 'press; b: close b; to s 90 80; release',
     {'a': 'focus; selection', 'b': 'press; closed', 's': 'enter 90 80'}),
    ('it comes back again', 'b: open b; to b 5 5; to a 60 60', None),
    ('a press opens a menu, which gets the pointer and the release',
     'press; a: popup menu a 0 0 40 40 grab; to a 20 20; to b 50 50; to a 20 20; release',
     {'a': 'press; mapped menu; leave; enter menu 20 20; leave menu; enter menu 20 20; release menu'}),
    ('a hold on the menu', 'press; to a 60 60; to b 50 50; release',
     {'a': 'press menu; motion menu 60 60; motion menu 690 50; release menu; leave menu'}),
    ('the focus goes to another window and closes the menu: the hold goes on',
     'to a 60 60; press; node b -f; to b 50 50; release',
     {'a': 'enter 60 60; press; closed menu; unfocus; motion 690 50; release; leave',
      'b': 'focus; selection; enter 50 50'}),
    ('the menu that has the pointer closes in a hold',
     'to a 60 60; press; a: popup menu a 0 0 40 40 grab; to a 20 20; node b -f; to b 50 50; release',
     {'a': 'enter 60 60; focus; selection; press; mapped menu; leave; enter menu 20 20; closed menu; unfocus',
      'b': 'leave; unfocus; focus; selection; enter 50 50'}),
    ('another window floats', 'node b -t floating', None),
    ('a press with the modifier on another window closes the menu and moves that window',
     'to a 60 60; press; a: popup menu a 0 0 40 40 grab; release; to b 10 10; hand: modifiers 64; press; '
     'pointer_by 30 0; release; hand: modifiers 0',
     {'a': 'motion 60 60; focus; selection; press; mapped menu; release; leave; closed menu; unfocus',
      'b': 'unfocus; focus; selection; enter 10 10'}),
    ('the window was moved', 'to b 10 10', {}),
    ('another button does not end the move', 'hand: modifiers 64; press; press 273; release 273; pointer_by 30 0; release; hand: modifiers 0', {}),
    ('it was moved again', 'to b 10 10', {}),
    ('back', 'node b -t tiled; to a 50 50', None),
    ('a press gives the focus first: a middle click pastes the selection, which comes with the focus',
     'ipc config focus_follows_pointer false; node b -f; press 274; release 274',
     {'a': 'focus; selection; press 274; release 274', 'b': 'unfocus'}),
    ('a menu in a drag takes the release from it',
     'press; a: drag a; pointer_by 1 0; a: popup menu a 0 0 40 40 grab; release',
     {'a': 'press; leave; drag-enter 51 50; closed menu; drag-leave; drag-cancelled; enter 51 50'}),
    ('the next click gives the focus', 'to b 50 50; press; release',
     {'a': 'leave; unfocus', 'b': 'enter 50 50; focus; selection; press; release'}),
    ('the monitor under a held pointer goes: the pointer jumps to the other one, and its window knows where it is',
     'to a 50 50; press; to s 90 80; ipc monitor HEADLESS-2 --mirror HEADLESS-1; measure; to a 60 60; release; '
     'ipc monitor HEADLESS-2 --mirror off; measure',
     {'a': 'enter 50 50; focus; selection; press; motion 1370 80; motion 60 60; release', 'b': 'leave; unfocus'}),
    ('behind the lock too', 'hand: listen pointer; hand: lock; heard hand locked; forget; move 100 100; press; move 1500 200; release',
     {'hand': 'enter HEADLESS-1 100 100; press HEADLESS-1; motion HEADLESS-1 1500 200; release HEADLESS-1; leave HEADLESS-1; enter HEADLESS-2 220 200'}),
    ('the session opens', 'hand: unlock', None),
]


# --- covers: what lies over the windows changes below a pointer that rests at 100 100 of a, and no window moves
CLICK = 'settle; press; release'
ON_BAR, ON_MENU = 'enter 100 100; press; release', 'leave; enter menu 20 30; press menu; release menu'
ON_A = {'a': 'enter 100 100; press; release', 'bar': 'leave'}
COVERS = [
    ('a panel opens', f'bar: layer bar overlay 0; {CLICK}', {'a': 'leave', 'bar': f'mapped; {ON_BAR}'}),
    ('it hides', f'bar: unmap bar; {CLICK}', ON_A),
    ('it is there again', f'bar: layer bar overlay 0; {CLICK}', {'a': 'leave', 'bar': f'mapped; {ON_BAR}'}),
    ('it gets smaller', f'bar: place bar 0 50; {CLICK}', ON_A),
    ('it grows', f'bar: place bar 0 200; {CLICK}', {'a': 'leave', 'bar': ON_BAR}),
    ('it moves away', f'bar: place bar 300 200; {CLICK}', ON_A),
    ('it moves back', f'bar: place bar 60 200; {CLICK}', {'a': 'leave', 'bar': 'enter 100 40; press; release'}),
    ('it lets the pointer through', f'bar: reach bar 20; {CLICK}', ON_A),
    ('and no longer', f'bar: reach bar 90; {CLICK}', {'a': 'leave', 'bar': 'enter 100 40; press; release'}),
    ('a menu of it opens and hides', f'bar: popup menu bar 80 10 60 60; {CLICK}; bar: unmap menu; {CLICK}',
     {'bar': f'mapped menu; {ON_MENU}; leave menu; enter 100 40; press; release'}),
    ('a menu goes', f'bar: close menu; bar: popup menu bar 80 10 60 60; {CLICK}; bar: close menu; {CLICK}',
     {'bar': f'closed menu; mapped menu; {ON_MENU}; closed menu; enter 100 40; press; release'}),
    ('it goes', f'bar: close bar; {CLICK}', {'a': ON_A['a'], 'bar': 'closed'}),
    # A frame of the bar on its way there makes shale look for the pointer, and the bar gets the point of that moment first.
    ('it opens from half its size', f'ipc config animation.profile grow; bar: layer bar overlay 0; still; pointed bar 100 100; forget; {CLICK}', {'bar': 'press; release'}),
    ('it opens in a hold', f'bar: close bar; settle; press; bar: layer bar overlay 0; still; release; {CLICK}',
     {'a': 'enter 100 100; press; release; leave', 'bar': f'closed; mapped; {ON_BAR}'}),
    ('and goes in one', f'press; bar: close bar; release; {CLICK}', {'a': ON_A['a'], 'bar': 'press; closed'}),
    ('a menu of a window', f'a: popup menu a 80 70 60 60; {CLICK}; a: close menu; {CLICK}',
     {'a': f'mapped menu; {ON_MENU}; closed menu; enter 100 100; press; release'}),
    ('a game holds the pointer', f'a: lock-pointer a; bar: layer bar overlay 0; still; {CLICK}; pointer_by 5 0',
     {'a': 'locked-pointer; press; release', 'bar': 'mapped'}),
    ('it lets go', f'a: free; {CLICK}', {'a': 'leave', 'bar': ON_BAR}),
    ('the game holds it again', 'bar: close bar; settle; a: lock-pointer a', {'a': 'enter 100 100; locked-pointer', 'bar': 'closed'}),
    # a draws again without the focus, and that looks for the pointer: in an animation it would find a bar on its way
    ('a launcher takes the keyboard, and with it the pointer', f'ipc config animation.profile none; bar: layer bar overlay 0 exclusive; still; {CLICK}',
     {'a': 'unlocked-pointer; leave', 'bar': f'mapped; {ON_BAR}'}),
    ('the game gets both back', f'bar: close bar; {CLICK}; pointer_by 5 0',
     {'a': 'enter 100 100; locked-pointer; press; release', 'bar': 'closed'}),
]


# --- focus: the pointer and the focus follow each other only when the user wants it
def policy(*keys):
    return '; '.join(f'ipc config {key} {"true" if key in keys else "false"}' for key in
                     ('focus_follows_pointer', 'pointer_follows_focus', 'pointer_follows_monitor'))


FFP, PFF, PFM = 'focus_follows_pointer', 'pointer_follows_focus', 'pointer_follows_monitor'
FOCUS = [
    ('by default the pointer gives no focus', 'to a 100 100', {'a': 'motion 100 100'}),
    ('by default the focus does not move the pointer', 'node b -f; ipc monitor HEADLESS-2 -f',
     {'b': 'focus; unfocus', 's': 'unfocus; focus'}),
    ('a new layer goes to the monitor with the focus, not to the one with the pointer',
     'bar: layer bar top 32; rest; move 1300 10; bar: close bar; rest; to a 100 100',
     {'a': 'leave; enter 100 100', 's': 'enter 20 10; leave', 'bar': 'mapped; enter 20 10; closed'}),
    # focus_follows_pointer
    ('a motion inside a window gives no focus', f'{policy(FFP)}; to a 110 110', {'a': 'motion 110 110'}),
    ('a motion into a window does', 'to b 60 100', {'a': 'leave', 'b': 'enter 60 100; focus', 's': 'unfocus'}),
    ('and on another monitor', 'to s 100 100', {'b': 'leave; unfocus', 's': 'enter 100 100; focus'}),
    ('not with a button held', 'press; to b 60 100; release',
     {'b': 'enter 60 100', 's': 'press; motion -580 100; release; leave'}),
    ('not in the overview', 'ipc overview open; to a 100 100; ipc overview close',
     {'a': 'enter 100 100', 'b': 'leave'}),
    ('a small motion after the overview', 'pointer_by 4 0', {'a': 'motion 104 100'}),
    ('a small motion after a lock', 'hand: lock; heard hand locked; hand: unlock; settle; pointer_by 4 0',
     {'a': 'leave; enter 104 100; motion 108 100', 's': 'unfocus; focus', 'hand': 'locked'}),
    ('a small motion after a swap', 'node a -s b; node s -f; pointer_by 4 0',
     {'a': 'focus; leave; unfocus', 'b': 'enter 108 100; motion 112 100', 's': 'unfocus; focus'}),
    ('a bar comes under the pointer', 'node a -s b; node a -f; bar: layer bar top 32; rest; move 100 10; node s -f',
     None),
    ('a small motion after the bar closed', 'bar: close bar; rest; pointer_by 4 0',
     {'a': 'enter 100 10; motion 104 10', 'bar': 'closed'}),
    ('to b', 'to b 60 100; node s -f', None),
    ('b goes, a gets its space', 'b: close b', None),
    ('a small motion after a window closed', 'pointer_by 4 0', {'a': 'motion 704 100'}),
    ('b again, and two windows on the other monitor', 'node a -f; b: open b; node s -f; t: open t; to t 580 100',
     None),
    ('a window gets the space of a closed one and has not drawn there: a small motion',
     's: freeze s; t: close t; node a -f; pointer_by 4 0',
     {'a': 'focus', 's': 'focus; unfocus', 't': 'closed'}),
    ('a motion into it', 'to a 100 100; move 2500 100', {'a': 'enter 100 100; leave; unfocus', 's': 'focus'}),
    ('it draws', 's: thaw s; rest', {'s': 'enter 1220 100'}),
    # pointer_follows_focus
    ('the focus by pointer does not move the pointer', f'{policy(FFP, PFF)}; to a 100 100',
     {'a': 'enter 100 100; focus', 's': 'leave; unfocus'}),
    ('to another window', f'{policy(PFF)}; node b -f', {'a': 'unfocus; leave', 'b': 'focus; enter 320 360'}),
    ('to another monitor', 'node s -f', {'b': 'unfocus; leave', 's': 'focus; enter 640 360'}),
    ('a click does not move the pointer', 'to b 60 100; press; release',
     {'b': 'enter 60 100; focus; press; release', 's': 'leave; unfocus'}),
    ('nor does a change with a button held', 'press; node s -f; release',
     {'b': 'press; unfocus; release', 's': 'focus'}),
    ('nor one in the overview', 'ipc overview open; node a -f; ipc overview close',
     {'a': 'focus', 'b': 'leave; enter 60 100', 's': 'unfocus'}),
    ('nor a click in the overview',
     'ipc overview open --style workspaces --filter current-workspace; to s 700 420; press; release',
     {'a': 'unfocus', 'b': 'leave', 's': 'focus; enter 700 420'}),
    ('a button that goes down before the overview and up in it',
     'press; ipc overview open --style workspaces; release; ipc overview close', {'s': 'press; leave; enter 700 420'}),
    ('holds the pointer no longer', 'press; release; to b 60 100; to s 700 420',
     {'s': 'press; release; leave; enter 700 420', 'b': 'enter 60 100; leave'}),
    ('nor Escape, after a move of the choice', 'ipc overview open --style workspaces; key 15; key 1',
     {'s': 'leave; enter 700 420'}),
    ('nor a key without a bind, and no window gets it',
     'ipc overview open --style workspaces; hand: modifiers 4; key 25; hand: modifiers 0; ipc overview close',
     {'s': 'leave; enter 700 420'}),
    ('a key in the overview does', 'ipc overview open --style workspaces; key 15; key 28',
     {'a': 'focus; enter 320 360', 's': 'leave; unfocus; enter 700 420; leave'}),
    ('a new window in the place of a closed one, on a subspace of its own',
     'ipc subspace -f reuse; move 10 10; t: open t',
     {'a': 'unfocus; motion 10 10; leave', 't': 'mapped; focus; enter 640 360'}),
    ('again', 't: close t; move 10 10; t: open t',
     {'a': 'enter 10 10; leave', 't': 'closed; mapped; focus; enter 640 360'}),
    ('back', 't: close t; node s -f', None),
    # pointer_follows_monitor
    ('to the first monitor', f'{policy(PFM)}; ipc monitor HEADLESS-1 -f',
     {'a': 'focus', 'b': 'enter 0 360', 's': 'unfocus; leave'}),
    ('to the second monitor', 'ipc monitor HEADLESS-2 -f',
     {'a': 'unfocus', 'b': 'leave', 's': 'focus; enter 640 360'}),
    ('an empty subspace on it', 'move 10 10; ipc monitor HEADLESS-1 -f; ipc subspace -f reuse; settle; pointer_by 1 0',
     {'a': 'enter 10 10; focus; leave; unfocus', 'b': 'enter 0 360; leave', 's': 'leave; unfocus'}),
    ('another window of the same monitor', 'node s -f; to a 100 100; node s -f; node b -f; to a 100 100; node a -f',
     {'a': 'enter 100 100; leave; enter 100 100; focus',
      'b': 'focus; enter 0 360; leave; unfocus',
      's': 'focus; enter 641 360; leave; unfocus'}),
    # They do not chase each other
    ('all three', f'{policy(FFP, PFF, PFM)}; node b -f; pointer_by 4 0',
     {'a': 'unfocus; leave', 'b': 'focus; enter 320 360; motion 324 360'}),
    ('the monitor puts the pointer on a window that does not have the focus',
     f'{policy(FFP, PFM)}; node s -f; node a -f; pointer_by 4 0',
     {'a': 'focus',
      'b': 'unfocus; leave; enter 0 360; motion 4 360',
      's': 'focus; enter 640 360; unfocus; leave'}),
    ('a lock ignores the keys, and nothing follows after it',
     f'{policy(PFM)}; to a 100 100; hand: lock; heard hand locked; ipc monitor HEADLESS-2 -f; hand: unlock',
     {'a': 'enter 100 100; leave; unfocus; enter 100 100', 'b': 'leave', 's': 'focus', 'hand': 'locked'}),
    ('a press that the device sent twice counts as one',
     f'{policy(PFF)}; node a -f; press; press; release; node s -f',
     {'a': 'focus; motion 320 360; press; unfocus; leave', 's': 'unfocus; focus; enter 640 360'}),
    ('two windows on a hidden subspace of the other monitor, b had the focus last',
     f'{policy()}; t: open t; node t -w unseen; node b -w unseen; node b -f; '
     'node a -f; node s -f', None),
    ('the other one gets it without a detour over b', 'node t -f', {'s': 'unfocus', 't': 'focus'}),
]

# --- touch and pen: a window that takes them gets them, another one gets a pointer
FINGER = 'finger down 7 b 25 50; finger motion 7 b 35 50'
PEN_IN, PEN_OUT = 'stylus in b 25 50', 'stylus out b 25 50'
TOUCH = [
    ('the Overview takes the pen from a window', 'stylus in a 25 50; stylus down a 25 50; ipc overview open; stylus up a 25 50; '
     'fake pen out; ipc overview close', {'a': 'pen-in; pen-motion 25 50; pen-motion 25 50; pen-down; pen-up; pen-out; leave; enter 25 50'}),
    ('two fingers keep their numbers, and a cancel ends the rest',
     'finger down 1 a 25 50; finger down 2 a 10 20; finger motion 1 a 30 50; finger up 1; finger cancel 2',
     {'a': 'down 1 25 50; down 2 10 20; slide 1 30 50; up 1; touch-cancel'}),
    ('a tap on a window without touch is a click', 'finger down 3 b 25 50; finger up 3',
     {'a': 'leave', 'b': 'enter 25 50; press; release; leave'}),
    ('a slide on it is a drag, and a second finger does nothing',
     'finger down 4 b 10 50; finger down 5 b 400 50; finger motion 4 b 11 50; finger motion 5 b 450 50; '
     'finger motion 4 b 300 50; finger cancel 4; finger up 5',
     {'b': 'enter 10 50; motion 11 50; motion 300 50; press; release; leave'}),
    ('the pen on a window without pen: the tip, the side button, and nothing sticks when it goes away',
     'stylus in b 25 50; stylus down b 25 50; fake pen button 331 1; stylus up b 25 50; stylus down b 25 50; '
     'stylus out b 25 50',
     {'b': 'enter 25 50; press; press 273; release; press; release; release 273'}),
    ('every axis of the pen', 'stylus in a 25 50; fake pen axes; stylus out a 25 50',
     {'a': 'pen-in; pen-motion 25 50; pressure 49151; distance 16383; tilt 12 -3; rotation 45; slider 32767; '
           'wheel 15 0; pen-out'}),
    ('a pen press that goes onto a window with pen ends with the tip',
     'stylus in b 25 50; stylus down b 25 50; stylus move a 25 50; stylus up a 25 50; stylus out a 25 50',
     {'a': 'enter 25 50', 'b': 'press; motion -615 50; release; leave'}),
    ('a finger on no window sends nothing, also when it gets to one',
     'finger down 7 a 0 900; finger motion 7 a 25 50; finger up 7', {}),
    ('a panel of a monitor that is not there', 'fake panel DP-9; fake touch down 8 .25 .5; fake touch up 8', {}),
    ('the focus does not take the pointer from a finger that presses',
     'ipc config pointer_follows_focus true; finger down 4 b 10 50; finger motion 4 b 300 50; node a -f; finger up 4',
     {'a': 'leave', 'b': 'enter 10 50; motion 300 50; press; release; leave'}),
    ('nor from a pen',
     'stylus in b 25 50; fake pen button 331 1; node b -f; node a -f; fake pen button 331 0; stylus out b 25 50; '
     'ipc config pointer_follows_focus false',
     {'b': 'enter 25 50; press 273; release 273'}),
    # The window moves under a held press: its new place comes with the release
    ('b floats', 'node b -t floating; to a 25 50', None),
    ('the pen tip goes up', f'{PEN_IN}; stylus down b 25 50; node b -v 10 0; stylus up b 15 50; {PEN_OUT}',
     {'a': 'leave', 'b': 'enter 25 50; press; release; motion 15 50'}),
    ('the pen button goes up', f'{PEN_IN}; fake pen button 331 1; node b -v 10 0; fake pen button 331 0; {PEN_OUT}',
     {'b': 'motion 25 50; press 273; release 273; motion 15 50'}),
    ('the pen goes away', f'{PEN_IN}; stylus down b 25 50; fake pen button 331 1; node b -v 10 0; {PEN_OUT}',
     {'b': 'motion 25 50; press; press 273; release; release 273; motion 15 50'}),
    ('the finger goes up', f'{FINGER}; node b -v 10 0; finger up 7',
     {'b': 'motion 25 50; motion 35 50; press; release; leave; enter 25 50'}),
    ('the finger is cancelled', f'{FINGER}; node b -v 10 0; finger cancel 7',
     {'b': 'motion 35 50; press; release; leave; enter 25 50'}),
    # The client moves its window with the last press
    ('by finger',
     'finger down 7 a 25 50; where b; finger up 7; ' + FINGER + '; b: move b; finger motion 7 b 45 50; where b; '
     'finger up 7; finger down 7 b 35 50; where b; finger up 7',
     {'a': 'down 7 25 50; up 7',
      'b': 'at 370 144; motion 35 50; press; at 380 144; release; leave; enter 35 50; at 380 144; press; release; '
           'leave'}),
    ('by pen, which goes away',
     f'{PEN_IN}; stylus down b 25 50; b: move b; stylus move b 45 50; where b; {PEN_OUT}; '
     f'where b; {PEN_IN}',
     {'b': 'enter 25 50; press; at 400 144; release; at 400 144'}),
    ('by the pen after a finger: the last of the two ends it',
     f'{FINGER}; stylus down b 25 50; b: move b; stylus move b 45 50; where b; finger up 7; stylus move b 45 50; '
     'where b; stylus up b 45 50; stylus move b 45 50; where b; stylus out b 25 50',
     {'b': 'motion 35 50; press; motion 25 50; at 420 144; leave; at 440 144; enter 25 50; motion 45 50; at 460 144'}),
    ('a floats', 'node b -t tiled; node a -t floating', None),
    ('a window with touch', 'finger down 7 a 25 50; a: move a; finger motion 7 a 35 50; where a; finger up 7',
     {'a': 'down 7 25 50; touch-cancel; leave; at 330 144; enter 25 50'}),
    ('escape ends it',
     'finger down 7 a 25 50; a: move a; finger motion 7 a 35 50; where a; key 1; finger motion 7 a 45 50; where a; '
     'finger up 7',
     {'a': 'down 7 25 50; touch-cancel; leave; at 340 144; at 340 144; enter 45 50'}),
    ('a window with pen',
     'stylus in a 25 50; stylus down a 25 50; a: move a; stylus move a 35 50; where a; stylus up a 25 50; '
     'stylus out a 25 50',
     {'a': 'pen-in; pen-motion 25 50; pen-motion 25 50; pen-down; pen-up; pen-out; at 350 144; motion 25 50'}),
    ('not while the pen holds another window',
     'stylus in b 600 50; stylus down b 600 50; finger down 7 a 25 50; a: move a; finger motion 7 a 35 50; '
     'where a; finger up 7; stylus up b 600 50; stylus out b 600 50',
     {'a': 'leave; down 7 25 50; slide 7 35 50; at 350 144; up 7', 'b': 'enter 600 50; press; release'}),
    ('the finger is up already', 'finger down 7 a 25 50; finger up 7; a: move a; to a 60 60; where a',
     {'a': 'down 7 25 50; up 7; enter 60 60; at 350 144', 'b': 'leave'}),
    ('a back in its tile', 'node a -t tiled; to b 50 50', None),
    # A window that has still to draw its size is in the middle of its box
    ('a comes below the pointer once b has drawn', 'a: freeze a; node a -r .8', {'a': 'enter 498 50', 'b': 'leave'}),
    ('a tap beside the picture', 'finger down 7 a 5 50; finger up 7; stylus in a 5 50; stylus out a 5 50',
     {'a': 'down 7 5 50; up 7; pen-in; pen-motion 5 50; pen-out'}),
    ('a draws', 'a: thaw a; rest; to b 200 50', None),
    ('b too', 'b: freeze b; node a -r .2; settle; finger down 7 b 5 50; finger up 7',
     {'b': 'motion 5 50; press; release; leave'}),
    ('b draws', 'b: thaw b; node a -r .5; to s 50 50', None),
    # The end of all
    ('the window closes under the finger', 'finger down 7 a 25 50; a: close a; finger motion 7 b 100 50; finger up 7',
     {'a': 'down 7 25 50; closed'}),
    ('a again', 'a: open a', None),
    ('the touch goes on after it', 'finger down 7 a 25 50; finger up 7', {'a': 'down 7 25 50; up 7'}),
    # The Overview: a finger does what the pointer does
    ('a finger that shale takes away chooses nothing',
     'ipc overview open --style workspaces --filter current-workspace; finger down 7 b 320 360; finger cancel 7', {'s': 'leave'}),
    ('a tap on a window', 'finger down 7 b 320 360; finger up 7; is_ b focused True', {'b': 'enter 320 360'}),
    # A layer
    ('a layer', 'ipc monitor HEADLESS-1 -f; bar: layer bar top 32; rest', None),
    ('the pen goes on over a window', 'fake pen in .05 .02; fake pen down .05 .02; fake pen move .05 .3; fake pen up .05 .3; fake pen out .05 .3',
     {'bar': 'pen-in; pen-motion 128 14.3984; pen-motion 128 14.3984; pen-down; pen-motion 128 216; pen-motion 128 216; pen-up; pen-out'}),
    ('the layer goes', 'bar: close bar; to s 50 50', None),
    ('the devices go away',
     'stylus in a 25 50; fake pad attach; fake pad ring; fake unplug; to a 50 50; press; release',
     {'a': 'pen-in; pen-motion 25 50; pad-in; pad-ring 45; pen-out; pad-out; enter 50 50; press; release', 's': 'leave'}),
]


def touch_and_pen():
    with Stage() as stage:
        three(stage, 'pointer', 'touch', 'pen', b=['pointer'])
        stage.start('bar', 'pen')
        stage.ipc('monitor', 'HEADLESS-2', '-n', 'right')
        for name in 'right', 'HEADLESS-2', 'unknown:unknown:HEADLESS-2':
            stage.ipc('config', 'input.tablet_monitor', name)
            stage.do('fake pen in .05 .5; fake pen out .05 .5')
            stage.expect(f'a pen for the monitor {name}', s='pen-in; pen-motion 64 360; pen-out')
        stage.ipc('config', 'input.tablet_monitor', '')
        run(stage, TOUCH)


def panels():
    """A touch panel that names no monitor belongs to the only monitor, or to the only one inside the case."""
    for first, seconds in (('DP-1', {None: 1, 'DP-2': 0, 'eDP-1': 2, 'LVDS-1': 2, 'DSI-1': 2}),
                           ('eDP-1', {'DP-2': 1, 'DSI-1': 0})):
        with tempfile.NamedTemporaryFile('w+') as names:
            def name(connector, names=names):
                names.seek(0)
                names.write(f'{connector} maker model {connector}\n')
                names.truncate()
                names.flush()
            name(first)
            with Stage(FAKE_EDID=names.name, WLR_HEADLESS_OUTPUTS='1') as stage:
                stage.fake('panel')
                stage.open('a', 'touch')
                for second, want in seconds.items():
                    if second is not None:
                        name(second)
                        stage.signal(signal.SIGUSR2)
                        stage.until(lambda: second in [m['connector'] for m in stage.state().monitors.values()], second)  # noqa: B023
                        stage.ipc('monitor', second, '-f')
                        stage.open('b', 'touch')
                    stage.forget()
                    stage.do('fake touch down 7 .5 .5; fake touch up 7')
                    stage.settle()
                    got = [client for client, events in stage.news().items() if events.startswith('down')]
                    assert got == [[], ['a'], ['b']][want], f'{first} and {second}: the touch goes to {got}'
                    if second is not None:
                        stage.named['b']('close', 'b')
                        stage.signal(signal.SIGHUP)
                        stage.until(lambda: second not in [m['connector'] for m in stage.state().monitors.values()], second)  # noqa: B023


# --- games and touchpads: relative motion, gestures, and what holds the pointer
SUPER = 'hand: modifiers 64; press; pointer_by 5 0; release; hand: modifiers 0'
GAMES = [
    ('a relative motion', 'to a 30 30; pointer_by 5 0', {'a': 'motion 30 30; relative 25 -670; relative 5 0; motion 35 30'}),
    ('a floats', 'node a -t floating; to a 30 30', None),
    ('not when the user moves the window', f'{SUPER}', {}),
    ('not in the overview', 'ipc overview open; pointer_by 5 0; ipc overview close', {'a': 'leave; enter 35 30'}),
    ('a in its tile', 'node a -t tiled', None),
    ('not while it is locked', 'hand: lock; heard hand locked; pointer_by 5 0; hand: unlock',
     {'a': 'leave; enter 365 174', 'hand': 'locked'}),
    ('nor to a window without the pointer', 'to b 30 30; pointer_by 5 0; to a 30 30',
     {'a': 'leave; enter 30 30', 'b': 'enter 30 30; relative 5 0; motion 35 30; leave'}),
    ('a swipe', 'fake swipe begin; fake swipe update; fake swipe end', {'a': 'swipe 3; swipe-by 2.5 -1; swipe-end'}),
    ('a pinch', 'fake pinch begin; fake pinch update; fake pinch end',
     {'a': 'pinch 3; pinch-by 2.5 -1 1.5 30; pinch-end'}),
    ('a hold', 'fake hold begin; fake hold end', {'a': 'hold 3; hold-end'}),
    ('the pointer leaves in a swipe', 'fake swipe begin; to b 30 30; fake swipe update; fake swipe end',
     {'a': 'swipe 3; leave; swipe-cancel', 'b': 'enter 30 30'}),
    ('a gesture while it is locked',
     'hand: lock; heard hand locked; fake swipe begin; hand: unlock; fake swipe end; to a 30 30',
     {'a': 'enter 30 30', 'b': 'leave; enter 30 30; leave', 'hand': 'locked'}),
    # A window locks the pointer
    ('the motion goes on without the pointer', 'a: lock-pointer a; pointer_by 5 0',
     {'a': 'locked-pointer; relative 5 0'}),
    ('the focus goes to another window', 'node b -f', {'a': 'unlocked-pointer'}),
    ('and comes back', 'node a -f; pointer_by 5 0', {'a': 'locked-pointer; relative 5 0'}),
    # The mouse of a VM, VNC: it tells places, and the pointer stands still
    ('a device that tells places turns the view too', 'to a 60 50; to a 70 50; to a 70 50',
     {'a': 'relative 30 20; relative 10 0'}),
    ('a mouse between', 'pointer_by 5 0; to a 60 50', {'a': 'relative 5 0; relative -10 0'}),
    ('the window hides', 'node a -g minimized=on', {'a': 'unlocked-pointer; leave'}),
    ('it shows', 'node a -g minimized=off; node a -f; to a 30 30', {'a': 'enter 30 30; locked-pointer; relative -30 -20'}),
    ('it goes to another subspace', 'node a -w away',
     {'a': 'unlocked-pointer; leave', 'b': 'enter 30 30'}),
    ('it comes back', 'node a -w home; node a -f; to a 30 30', {'a': 'enter 30 30; locked-pointer', 'b': 'leave'}),
    ('it goes beside a window of another subspace', 'node b -w away; node a -n b', {'a': 'unlocked-pointer; leave'}),
    ('both come back', 'node a -w home; node b -w home; node a -f; rest; a: free; to a 30 30; a: lock-pointer a', None),
    ('another subspace comes', 'ipc subspace -f away', {'a': 'unlocked-pointer; leave'}),
    ('and goes', 'ipc subspace -f home; node a -f; to a 30 30', {'a': 'enter 30 30; locked-pointer'}),
    ('the overview', 'ipc overview open; ipc overview close; to a 30 30',
     {'a': 'leave; unlocked-pointer; enter 30 30; locked-pointer'}),
    ('ctrl, alt and escape', 'hand: modifiers 12; key 1; hand: modifiers 0; pointer_by 5 0',
     {'a': 'unlocked-pointer; relative 5 0; motion 35 30'}),
    ('the session locks', 'hand: lock; heard hand locked; hand: unlock',
     {'a': 'leave; enter 35 30; locked-pointer', 'hand': 'locked'}),
    ('the window lets it go', 'a: free; pointer_by 5 0', {'a': 'relative 5 0; motion 40 30'}),
    ('and asks for a place', 'a: lock-pointer a; a: hint a 100 80; a: free; pointer_by 5 0',
     {'a': 'locked-pointer; motion 100 80; relative 5 0; motion 105 80'}),
    ('for one outside of it', 'a: lock-pointer a; a: hint a 5000 80; a: free; pointer_by 5 0',
     {'a': 'locked-pointer; relative 5 0; motion 110 80'}),
    # A window keeps the pointer in a part of it
    ('a motion ends at the edge of the part', 'to a 30 30; a: confine a 20 20 20 20; pointer_by 100 0',
     {'a': 'motion 30 30; relative -80 -50; confined; relative 100 0; motion 39 30'}),
    ('the part moves away from the pointer', 'a: confine a 60 60 20 20; pointer_by 1 0',
     {'a': 'unconfined; relative 1 0; motion 40 30'}),
    ('it ends', 'a: free; pointer_by 1 0', {'a': 'relative 1 0; motion 41 30'}),
    ('the window moves the part away', 'node a -t floating; settle; to a 100 30; a: confine a 90 20 20 20; node a -v -50 0; settle; pointer_by 1 0',
     {'a': 'leave; enter 100 30; confined; motion 150 30; unconfined; relative 1 0; motion 151 30', 'b': 'enter 41 30; leave'}),
    ('it floats no longer', 'a: free; node a -t tiled; to a 40 30', None),
    ('once',
     'to a 30 30; a: confine a 20 20 20 20 once; to b 30 30; node b -f; node a -f; to a 30 30; pointer_by 100 0',
     {'a': 'motion 30 30; relative -10 0; confined; motion 39 30; relative 640 0; unconfined; motion 30 30; relative -640 0; '
           'relative 100 0; motion 130 30'}),
    ('once, and the part goes away',
     'a: free; to a 30 30; a: confine a once; a: confine a 60 60 20 20; pointer_by 100 0',
     {'a': 'motion 30 30; relative -100 0; confined; unconfined; relative 100 0; motion 130 30'}),
    ('the window closes with its lock', 'a: free; to a 30 30; a: lock-pointer a; a: hint a 100 80; a: close a; settle',
     {'a': 'motion 30 30; relative -100 0; locked-pointer; closed; unlocked-pointer -', 'b': 'enter 30 30'}),
]


def games():
    with Stage(WORKSPACES) as stage:
        three(stage, 'pointer', 'relative', 'gestures')
        stage.named['hand'] = stage.hand
        run(stage, GAMES)
        # A game on X11 turns the view with each motion, and it holds the pointer a moment longer than its lock lasts
        stage.x11_display()
        stage.start('new', 'pointer')
        stage.open('x', program='X11_TEST_CLIENT_BIN')
        run(stage, [
            ('x gets the pointer', 'node x -f; rest; to x 30 30', None),
            # There and back: the pointer is at 30 30 also when it moves before the lock is there
            ('a game on X11', 'x: turn x; settle; pointer_by 5 0; pointer_by -5 0',
             {'x': 'turn 100 75; turn 105 75; turn 100 75'}),
            ('a new window gets the focus, and the view stays', 'new: open new; rest; settle',
             {'x': 'unfocus', 'new': 'mapped'}),
            ('a bar moves the game down and keeps the focus: a click is at the place of the pointer',
             'new: layer bar top 8 exclusive; rest; settle; x: ungrab x; press; release',
             {'new': 'mapped bar', 'x': 'press 30 22; release 30 22'}),
            ('the game has the focus', 'new: close bar; node x -f; settle; to x 30 30', None),
            ('it turns again', 'x: turn x; settle; pointer_by 5 0; pointer_by -5 0', None),
            ('a launcher takes the pointer from the game', f'new: layer launcher overlay 0 exclusive; {CLICK}',
             {'new': 'mapped launcher; enter launcher 670 30; press launcher; release launcher', 'x': 'unfocus'}),
            # X tells the focus and the place of the pointer in any order
            ('and the game gets it back', 'new: close launcher; settle; forget; press; release; pointer_by 5 0',
             {'x': 'press 30 30; release 30 30; turn 35 30'})])


# A game that holds the pointer: the pointer goes where shale puts the window, and the motion goes on. Also where a
# window on X11 has its pointer then: X keeps that at the edge of a window that moves.
MOTION = 'pointer_by 0 5; pointer_by 0 -5'
TRIPS = [
    ('it swaps with its neighbour', 'node g -s b', 639),
    ('to another monitor', 'node g -m HEADLESS-2 -f', 0),
    ('back', 'node g -m HEADLESS-1 -f', 639),
]
TRAVELS = """
config("monitor.primary", "HEADLESS-2")
workspace("home", {"HEADLESS-1"}, {"HEADLESS-2", "any"})
"""


def travels():
    held = 'relative 0 5; relative 0 -5'
    for x11 in (False, True):
        with Stage(TRAVELS, **{'WAYLAND_DEBUG': 'server'} if x11 else {}) as stage:
            stage.unplug = lambda: stage.signal(signal.SIGHUP)  # noqa: B023
            stage.x11_display()
            stage.named['hand'] = stage.hand
            stage.ipc('monitor', 'HEADLESS-1', '-f')
            stage.open('b')
            if x11:
                stage.open('g', program='X11_TEST_CLIENT_BIN')  # a click waits until X knows its place
                stage.do('rest; to g 100 75; press; release; heard g release g 100 75')
            else:
                stage.open('g', 'pointer', 'relative', 'keyboard')
            # The game on X11 has its pointer where the click was. So no motion is on its way when the session locks
            run(stage, [('a game', 'g: turn g' if x11 else 'rest; to g 30 40; g: lock-pointer g', None)])
            if x11:  # the lock comes from Xwayland, after the answer of the game
                stage.until(lambda: re.search(r'zwp_locked_pointer_v1#\d+\.locked', stage.log.read_text()), 'the lock of the game')  # noqa: B023
            run(stage, [
                ('nothing of a locked session', 'hand: lock; heard hand locked; pointer_by 800 0; key 30; press; release',
                 {'g': 'unfocus' if x11 else 'leave; unlocked-pointer; unfocus', 'hand': 'locked'}),
                ('the unlock does not tell it of the motion', 'hand: unlock',
                 {'g': 'focus' if x11 else 'focus; enter 30 40; locked-pointer'})])
            for what, steps, x in TRIPS:
                run(stage, [(what, f'{steps}; rest', {'g': f'turn {x} 75'} if x11 else {}),
                            (f'{what}: the motion goes on', MOTION, {'g': f'turn {x} 80; turn {x} 75' if x11 else held})])
            if not x11:
                run(stage, [
                    ('it lets go when the session locks, as GLFW, and moves before it holds the pointer again',
                     'hand: lock; heard hand locked; g: free; pointer_by 800 0; hand: unlock; node g -s b; rest', None),
                    ('it can hold it', f'g: lock-pointer g; {MOTION}', {'g': f'locked-pointer; {held}'}),
                    ('it goes back', 'node g -s b; rest', None),
                    ('it holds the pointer at its far corner', 'g: free; to g 600 700; g: lock-pointer g; settle', None),
                    ('it moves to a smaller monitor', 'ipc monitor HEADLESS-2 --scale 2; node g -m HEADLESS-2 -f; rest; g: free', None),
                    ('which does not show that place: the pointer is in the middle, as that of a game', 'pointer_by 8 0; pointer_by -8 0',
                     {'g': 'relative 8 0; motion 328 180; relative -8 0; motion 320 180'}),
                    ('it gets smaller again, asks for a place and lets go',
                     'ipc monitor HEADLESS-2 --scale 1; rest; to g 1200 600; g: lock-pointer g; ipc monitor HEADLESS-2 --scale 2; rest; settle; '
                     'g: hint g 100 80; g: free; pointer_by 8 0',
                     {'g': 'motion 1200 600; relative 880 420; locked-pointer; motion 100 80; relative 8 0; motion 108 80'}),
                    ('and back', 'g: lock-pointer g; ipc monitor HEADLESS-2 --scale 1; node g -m HEADLESS-1 -f; rest; settle', None),
                    ('it asks for fullscreen on the first monitor, as GLFW after a guess: it stays on its own', f'g: full g; rest; settle; {MOTION}; where g',
                     {'g': f'{held}; at 0 0'}),
                    ('the same before its window shows: it goes there', 'g: free; g: unmap g; forget; g: full g; g: open g; rest; settle; forget; where g', {'g': 'at 1280 0'}),
                    ('it holds the pointer there', 'to g 30 40; g: lock-pointer g; settle', None),
                    ('that monitor goes away', f'unplug; rest; settle; {MOTION}; where g', {'g': f'{held}; at 0 0'})])
            else:
                def free():
                    stage.do(f'{MOTION}; to g 600 700; press; release; settle')
                    return 'release 600 700' in stage.news().get('g', '')
                stage.do('g: ungrab g')
                stage.until(free, 'Xwayland to end its lock')
                stage.forget()
                run(stage, [
                    ('a game that reads the raw motion takes the pointer at its far corner', f'g: turn g raw; rest; settle; {MOTION}', {'g': 'raw 0 5; raw 0 -5'}),
                    ('it moves to a smaller monitor', f'ipc monitor HEADLESS-2 --scale 2; node g -m HEADLESS-2 -f; rest; settle; {MOTION}',
                     {'g': 'raw 0 5; raw 0 -5'})])


# --- drags: of a text, and of a window
DRAGS = [
    ('a text goes to another client', 'to a 50 50; press; a: drag a; to b 60 60; to s 90 80; settle; release',
     {'a': 'motion 50 50; focus; press; leave; drag-dropped; drag-finished; drag-cancelled',
      'b': 'drag-enter 60 60; drag-leave',
      's': 'unfocus; drag-enter 90 80; drop text/plain; drag-leave; enter 90 80'}),
    ('inside one client', 'to a 50 50; press; a: drag a; pointer_by 5 0; settle; release',
     {'a': 'enter 50 50; press; leave; drag-enter 55 50; drop; drag-dropped; drag-leave; enter 55 50',
      's': 'leave'}),
    ('without a source, only for this client', 'press; a: drag a own; pointer_by 5 0; settle; release',
     {'a': 'press; leave; drag-cancelled; drag-leave -; enter 60 50'}),
    ('without a press', 'a: drag a bad; pointer_by 5 0', {'a': 'drag-cancelled; motion 65 50'}),
    ('the source goes away', 'press; a: drag a; to s 90 80; a: drop-source; release',
     {'a': 'press; leave', 's': 'drag-enter 90 80; drag-leave; enter 90 80'}),
    ('the focus goes to another window in a drag',
     'to a 50 50; press; a: drag a; node b -f; to s 90 80; settle; release',
     {'a': 'enter 50 50; press; leave; drag-dropped; unfocus; drag-finished; drag-cancelled',
      'b': 'focus',
      's': 'leave; drag-enter 90 80; drop text/plain; drag-leave; enter 90 80'}),
    ('the pointer does not follow the focus in a drag',
     'ipc config pointer_follows_focus true; to a 50 50; press; a: drag a; node b -f; release; '
     'ipc config pointer_follows_focus false',
     {'a': 'enter 50 50; focus; press; leave; unfocus; drag-cancelled; enter 50 50',
      'b': 'unfocus; focus',
      's': 'leave'}),
    ('fingers move the drag of the mouse, each on its own monitor', 'to a 50 50; press; a: drag a; finger down 7 b 30 30; '
     'finger motion 7 b 40 30; finger up 7; finger down 8 s 80 80; finger motion 8 s 90 80; settle; finger up 8; release',
     {'a': 'focus; press; leave; drag-dropped; unfocus; drag-finished; drag-cancelled',
      'b': 'unfocus; down 7 30 30; drag-enter 40 30; up 7; drag-leave',
      's': 'down 8 80 80; drag-enter 90 80; up 8; drop text/plain; drag-leave; focus; enter 90 80'}),
    ('the pointer is back', 'to a 50 50', None),
    # By finger
    ('by finger', 'finger down 7 a 50 50; a: drag a; finger motion 7 b 90 80; settle; finger up 7',
     {'a': 'focus; down 7 50 50; drag-enter 50 50; drag-leave; drag-dropped; drag-finished; drag-cancelled',
      'b': 'drag-enter 90 80; drop text/plain; drag-leave', 's': 'unfocus'}),
    ('without a source', 'finger down 7 a 50 50; a: drag a own; finger up 7',
     {'a': 'down 7 50 50; drag-leave -; up 7'}),
    ('the finger is cancelled', 'finger down 7 a 50 50; a: drag a; finger cancel 7',
     {'a': 'down 7 50 50; drag-enter 50 50; drag-leave; drag-cancelled; touch-cancel'}),
    ('another finger of the client is cancelled',
     'finger down 7 a 50 50; a: drag a; finger down 8 a 60 50; finger cancel 8; finger up 7',
     {'a': 'down 7 50 50; drag-enter 50 50; drag-leave; drag-cancelled; touch-cancel'}),
    ('the finger is up, and a later one is down',
     'finger down 7 a 50 50; finger down 8 a 60 50; finger up 7; a: drag a; finger up 8',
     {'a': 'down 7 50 50; down 8 60 50; up 7; drag-cancelled; up 8'}),
    ('by pen, to another monitor: the drag takes the pen as the pointer',
     'stylus in a 50 50; stylus down a 50 50; a: drag a; stylus move b 60 60; stylus move s 90 80; settle; '
     'stylus up s 90 80; stylus out s 90 80',
     {'a': 'pen-in; pen-motion 50 50; pen-motion 50 50; pen-down; pen-up; pen-out; leave; drag-dropped; '
           'drag-finished; drag-cancelled',
      'b': 'drag-enter 60 60; drag-leave',
      's': 'drag-enter 90 80; drop text/plain; drag-leave; enter 90 80'}),
    ('the source goes away under the pen, and the next click is a click',
     'stylus in a 50 50; stylus down a 50 50; a: drag a; stylus move b 60 60; a: drop-source; stylus up b 60 60; '
     'stylus out b 60 60; to a 70 60; press; release',
     {'a': 'pen-in; pen-motion 50 50; pen-motion 50 50; pen-down; pen-up; pen-out; '
           'enter 70 60; press; release',
      'b': 'drag-enter 60 60; drag-leave; enter 60 60; leave', 's': 'leave'}),
    ('the client moves the window with the same finger',
     'node a -t floating; settle; forget; finger down 7 a 50 50; a: drag a; a: move a; finger motion 7 a 60 50; '
     'where a; finger up 7',
     {'a': 'down 7 50 50; drag-enter 50 50; drag-leave; drag-cancelled; touch-cancel; at 330 144; enter 50 50',
      'b': 'leave'}),
    ('and with the mouse',
     'finger down 7 a 50 50; a: drag a; to a 50 50; press; a: move a; pointer_by 10 0; where a; release; '
     'pointer_by 10 0; where a; finger up 7',
     {'a': 'down 7 50 50; drag-enter 50 50; press; at 340 144; release; motion 60 50; at 340 144; drop; '
           'drag-dropped; drag-leave'}),
    ('a tiles', 'node a -t tiled; ipc monitor HEADLESS-1 -f; a: open tab; to a 50 50',
     None),
    # Of a window
    ('by finger, before the first motion', 'finger down 7 a 50 50; a: drag a tab; where a tab; finger cancel 7',
     {'a': 'unfocus tab; focus; down 7 50 50; drag-enter 50 50; drag-cancelled; at 42 42; drag-leave; drag-cancelled; touch-cancel'}),
    ('the Overview ends it', 'press; a: drag a tab; to b 90 80; ipc overview open; settle; ipc overview close; release; heard b enter b 90 80; to a 50 50',
     {'a': 'press; leave; drag-cancelled; enter 50 50', 'b': 'drag-enter 90 80; drag-leave; enter 90 80; leave'}),
    ('back', 'node tab -f; a: drop-source', None),
    ('a window', 'press; a: drag a tab; to s 90 80; where a tab; settle; release',
     {'a': 'unfocus tab; focus; press; leave; at 1362 72; drag-dropped; enter tab 8 8; '
           'drag-finished; drag-cancelled',
      's': 'drag-enter 90 80; drop text/plain; drag-leave'}),
    ('it is where it was dropped', 'where a tab; pointer_by 5 0', {'a': 'at 1362 72; motion tab 13 8'}),
    ('on nothing',
     'node s -w away; to a 50 50; press; a: drag a tab; move 1500 300; where a tab; settle; release; where a tab',
     {'a': 'leave tab; enter 50 50; press; leave; at 1492 292; drag-dropped; drag-cancelled; enter tab 8 8; '
           'at 1492 292'}),
    ('the source goes away, on another subspace',
     'to a 50 50; press; a: drag a tab; ipc subspace -f away; a: drop-source; pointer_by 5 0; where a tab; settle; '
     'release',
     {'a': 'leave tab; enter 50 50; press; leave; unfocus; at 1492 292', 's': 'focus; enter 55 50'}),
    ('it is on its own subspace still', 'ipc subspace -f home; to a 50 50; where a tab',
     {'a': 'focus; enter 55 50; motion 50 50; at 1492 292', 's': 'unfocus; leave'}),
    ('it goes to another subspace in the drag, and the source goes away',
     'press; a: drag a tab; node tab -w away; ipc subspace -f away; a: drop-source; pointer_by 5 0; where a tab; '
     'release; ipc subspace -f home',
     {'a': 'press; leave; unfocus; at 1492 292; focus; enter 55 50', 's': 'focus; enter 55 50; unfocus; leave'}),
    ('the focus goes to another window in the drag',
     'node tab -w home; node a -f; to a 50 50; press; a: drag a tab; node b -f; to b 90 80; settle; release; '
     'settle; where a tab',
     {'a': 'motion 50 50; press; leave; drag-dropped; unfocus; enter tab 8 8; drag-finished; drag-cancelled; '
           'at 722 72',
      'b': 'drag-enter 90 80; drop text/plain; drag-leave; focus'}),
    ('it is not on the monitor', 'a: unmap tab; to a 50 50; press; a: drag a tab; a: close tab; release',
     {'a': 'leave tab; enter 50 50; focus; press; leave; closed tab; drag-cancelled; enter 50 50',
      'b': 'enter 90 80; leave; unfocus'}),
    ('a drag still works', 'to a 50 50; press; a: drag a; to b 90 80; settle; release',
     {'a': 'press; leave; drag-dropped; drag-finished; drag-cancelled',
      'b': 'drag-enter 90 80; drop text/plain; drag-leave; enter 90 80'}),
    ('over nothing it leaves the last window, and the release drops nothing',
     'to a 50 50; press; a: drag a; to b 90 80; move 1500 300; settle; release',
     {'a': 'enter 50 50; press; leave; drag-cancelled', 'b': 'leave; drag-enter 90 80; drag-leave'}),
    ('the focus goes to another window in a drag and back: only one is active',
     'to a 50 50; press; a: drag a; node b -f; node a -f; settle; release',
     {'a': 'enter 50 50; press; leave; drag-cancelled; enter 50 50'}),
    ('a drag out of a menu: it is still one after the drag, and a click on another window closes it',
     'to a 50 50; press; release; a: popup menu a 100 100 40 40 grab; to a 110 110; press; a: drag menu; '
     'to b 60 60; settle; release; heard a drag-cancelled; to b 70 60; press; release',
     {'a': 'press; release; mapped menu; leave; enter menu 10 10; press menu; leave menu; drag-dropped; '
           'drag-finished; drag-cancelled; closed menu; unfocus',
      'b': 'drag-enter 60 60; drop text/plain; drag-leave; focus; enter 70 60'}),
]


def drags():
    with Stage(WORKSPACES) as stage:
        three(stage, 'pointer', 'keyboard', 'touch', 'pen', 'drag')
        run(stage, DRAGS)


# --- keyboard: a menu, a bar and a window take it from each other
MENU = 'a: popup menu a 100 100 40 40 grab'
KEYBOARD = [
    ('a window opens a menu', f'node b -f; to a 50 50; press; release; {MENU}',
     {'a': 'motion 50 50; focus; press; release; mapped menu', 'b': 'focus; unfocus', 's': 'unfocus'}),
    ('it stays when its window gets the focus again', 'node a -f', {}),
    ('and when a window opens on a subspace that is not on the monitor', 'ipc rule -a t workspace=away; t: open t',
     {'t': 'mapped'}),
    ('and when the pointer goes over the window and over the menu',
     'ipc config focus_follows_pointer true; to a 5 5; to a 110 110; ipc config focus_follows_pointer false',
     {'a': 'motion 5 5; leave; enter menu 10 10'}),
    ('a click on the menu', 'press; release', {'a': 'press menu; release menu'}),
    ('it closes when an empty subspace comes', 'ipc subspace -f empty', {'a': 'closed menu; unfocus'}),
    ('back', f'ipc subspace -f home; to a 50 50; press; release; {MENU}',
     {'a': 'focus; enter 110 110; motion 50 50; press; release; mapped menu'}),
    ('when a subspace with a window comes', 'ipc subspace -f away; ipc subspace -f home',
     {'a': 'closed menu; unfocus; leave; focus; enter 50 50', 't': 'focus; enter 50 50; unfocus; leave'}),
    ('when another window gets the focus', f'to a 50 50; press; release; {MENU}; node b -f',
     {'a': 'press; release; mapped menu; closed menu; unfocus', 'b': 'focus'}),
    ('a bar that takes the keyboard on demand does not close it',
     f'to a 50 50; press; release; {MENU}; '
     'move 2000 300; bar: layer bar top 32 demand; rest',
     {'a': 'focus; press; release; mapped menu; leave', 'b': 'unfocus', 'bar': 'mapped'}),
    # The pointer rests over s, and the menu had it: a click there is for s now
    ('one that takes it at once does', 'bar: layer bar top 32 exclusive',
     {'a': 'closed menu; unfocus', 's': 'enter 720 300', 'bar': 'focus'}),
    ('and no window gets the keyboard from it', 'node b -f; node a -f; key 48', {'bar': 'key 48 1; key 48 0'}),
    ('until the bar lets it go', 'bar: layer bar top 32 none; key 48',
     {'a': 'focus; key 48 1; key 48 0', 'bar': 'unfocus'}),
    ('a click on a bar on demand', 'bar: layer bar top 32 demand; move 100 10; press; release; key 48',
     {'a': 'unfocus', 's': 'leave', 'bar': 'enter 100 10; focus; press; release; key 48 1; key 48 0'}),
    ('a pen on it', 'node a -f; fake pen in .05 .02; fake pen down .05 .02; fake pen up .05 .02; fake pen out .05 .02; key 48',
     {'a': 'focus; unfocus', 'bar': 'unfocus; motion 128 14.3984; focus; press; release; key 48 1; key 48 0'}),
    ('a tap on it', 'node a -f; fake panel HEADLESS-1; fake touch down 7 .1 .02; fake touch up 7; key 48',
     {'a': 'focus; unfocus', 'bar': 'unfocus; focus; press; release; leave; key 48 1; key 48 0'}),
    ('a tap on one that knows touch', 'node a -f; card: layer card overlay 32 demand; rest; move 100 10; forget; fake touch down 7 .1 .02; fake touch up 7; '
     'key 48; card: close card; settle; fake touch down 7 .1 .02; fake touch up 7',
     {'a': 'unfocus; focus; unfocus', 'bar': 'enter 100 10; motion 128 14.3984; focus; press; release; leave', 'card': 'focus; down 7 128 14.3984; up 7; key 48 1; key 48 0; closed'}),
    ('the bar goes', 'move 2000 300; forget; bar: close bar; key 48', {'a': 'focus; key 48 1; key 48 0', 'bar': 'closed'}),
    ('a click on the menu of a window without the focus',
     'rest; to a 50 50; press; release; a: popup menu a 100 100 40 40; node b -f; to a 110 110; press; release',
     {'a': 'enter 50 50; press; release; mapped menu; unfocus; leave; enter menu 10 10; focus; press menu; '
           'release menu',
      'b': 'focus; unfocus',
      's': 'leave'}),
    ('the menu stays when its window floats', 'move 2000 300; node a -t floating',
     {'a': 'leave menu', 's': 'enter 720 300'}),
    ('and closes when the window goes to the scratchpad',
     'a: close menu; to a 50 50; press; release; '
     f'{MENU}; ipc scratchpad move drawer',
     {'a': 'closed menu; enter 50 50; press; release; mapped menu; closed menu; unfocus; leave',
      'b': 'focus; enter 370 194',
      's': 'leave'}),
    ('it comes back with the keyboard', 'ipc scratchpad toggle drawer',
     {'a': 'focus; enter 50 14', 'b': 'unfocus; leave'}),
    ('and goes with a menu', f'move 640 360; press; release; {MENU}; ipc scratchpad toggle drawer',
     {'a': 'motion 320 180; press; release; mapped menu; closed menu; unfocus; leave', 'b': 'focus; enter 640 360'}),
    ('a binding gives the focus', 'ipc wm --bind F9 -- $SHALEC_BIN node last -f; node s -f; node b -f', None),
    ('the window gets no part of its key', 'hand: key 67 1; heard s focus s; hand: key 67 0; key 65',
     {'b': 'unfocus', 's': 'focus; key 65 1; key 65 0'}),
    ('nor one that has the focus already', 'ipc wm --bind F9 -- $SHALEC_BIN node focused -f; key 67; key 65',
     {'s': 'key 65 1; key 65 0'}),
    ('a key that is held when the focus comes', 'hand: key 65 1; node b -f; hand: key 65 0',
     {'b': 'focus with a key; key 65 0', 's': 'key 65 1; unfocus'}),
    # While the Overview fades out, for a minute here, the keys are for the window again, but not the rest of a key that it had
    ('the Overview closes while a key is down', 'ipc config overview.animation minute; ipc overview open; hand: key 30 1; '
     'ipc overview close; hand: key 30 0; key 48', {'b': 'leave; key 48 1; key 48 0'}),
    ('Escape closes it', 'ipc overview open; key 1; key 48', {'b': 'key 48 1; key 48 0'}),
    ('a bind runs, and opens it again', 'key 68; key 30; key 1; key 1; key 48', {'b': 'key 48 1; key 48 0'}),
    ('the pointer comes back at the end', 'ipc overview open; ipc config overview.animation none; ipc overview close',
     {'b': 'enter 640 360'}),
]


# What is asked while a launcher has the keyboard, and who has it when the launcher closes: the last one asked for.
# A new window that would get the focus asks for it.
# h is on a hidden subspace, and d in the scratchpad pad.
LAUNCHER = [
    ('', 'b'), ('node h -f', 'h'), ('node h -f; ipc subspace -f HEADLESS-1/home', 'b'), ('ipc subspace -f HEADLESS-1/away', 'h'),
    ('ipc monitor -f HEADLESS-2', 's'), ('node h -f; ipc monitor -f HEADLESS-2', 's'), ('ipc scratchpad toggle pad', 'd'),
    ('ipc scratchpad hide pad', 'b'), ('ipc scratchpad toggle pad; node h -f', 'h'),
    ('ipc scratchpad toggle pad; ipc scratchpad hide pad', 'b'), ('t: open t', 't'),
    ('t: open t; t: close t', 'b'), ('node h -f; t: open t', 't'), ('t: open t; node h -f', 'h'),
    ('t: open t; ipc subspace -f HEADLESS-1/away', 'h'), ('node h -f; ipc rule -a t workspace=away; t: open t', 'h'),
    ('ipc rule -a t workspace=away go_to_window=on; t: open t', 't'), ('ipc rule -a t minimized=on; t: open t', 'b'),
    ('node b -t fullscreen; t: open t; node b -t tiled', 'b'),
    # A press on the layer: a capture tool takes its picture with it
    ('ipc scratchpad toggle pad; move 100 10; press; release', 'd'),
    ('ipc scratchpad toggle pad; ipc monitor -f HEADLESS-2', 's'), ('ipc scratchpad toggle pad; ipc subspace -f HEADLESS-1/empty', None)]
if FAKES:
    LAUNCHER += [('ipc scratchpad toggle pad; fake panel HEADLESS-1; fake touch down 7 0.1 0.01; fake touch up 7', 'd')]


# A binding on the release: its press goes to no window either, and with ~ both parts do. E is key 18.
# The chord, the steps, what s gets, and how often the command runs
CHAIN = 'hand: modifiers 64; key 17; hand: modifiers 0'  # super+w
CTRL_SHIFT_E = 'hand: key 29 1; hand: key 42 1; hand: modifiers 5; key 18; hand: key 42 0; hand: key 29 0; hand: modifiers 0'
RELEASES = [
    ('@super+e', 'hand: modifiers 64; key 18; hand: modifiers 0', '', 1),
    ('@super+e', 'hand: modifiers 64; hand: key 18 1; hand: modifiers 0; hand: key 18 0', '', 0),  # super goes first
    ('~@super+e', 'hand: modifiers 64; key 18; hand: modifiers 0', 'key 18 1; key 18 0; ', 1),
    ('super+w;@e', f'{CHAIN}; key 18', '', 1),
    ('super+w;~@e', f'{CHAIN}; key 18', 'key 18 1; key 18 0; ', 1),
    ('super+w:@e', f'{CHAIN}; key 18; key 18; key 1', '', 2),  # Escape ends the table
    ('super+w:e', f'{CHAIN}; key 18; hand: modifiers 2; key 1; hand: modifiers 0; key 18', 'key 18 1; key 18 0; ', 1),  # also with Caps Lock
    # A modifier alone is no part of a chain and goes to the window, but where the chain waits for it.
    *((chord, f'{CHAIN}; {steps}', 'key 29 1; key 42 1; key 42 0; key 29 0; ' * (times if CTRL_SHIFT_E in steps else 0), times)
      for chord, steps, times in (
          ('super+w;ctrl+shift+e', CTRL_SHIFT_E, 1), ('super+w;@ctrl+shift+e', CTRL_SHIFT_E, 1),
          ('super+w:ctrl+shift+e', f'{CTRL_SHIFT_E}; {CTRL_SHIFT_E}; key 1', 2),
          ('super+w;shift_l', 'key 42', 1), ('super+w;@shift_l', 'key 42', 1))),
    ('@e', 'node b -f; hand: key 18 1; node s -f; hand: key 18 0', 'unfocus; focus; ', 1),
    ('@e', 'ipc overview open; key 18; ipc overview close; key 18', '', 1),  # only the one after the Overview
    ('@e', 'ipc overview open; hand: key 18 1; ipc overview close; hand: key 18 0', '', 0)]


def releases(stage):
    ran = []
    for number, (chord, steps, want, times) in enumerate(RELEASES):
        stage.ipc('wm', '--bind', chord, '--', 'sh', '-c', f'echo {number} >$BOUND')
        stage.do(f'node s -f; forget; {steps}; key 65')
        stage.expect(f'{chord}, {steps}', s=f'{want}key 65 1; key 65 0',
                     b='focus; unfocus' if 'b -f' in steps else 'leave; enter 640 360' if 'overview' in steps else '')
        ran += [b'%d' % number] * times
        stage.wait(lambda: len(stage.bound) >= len(ran), f'the command of {chord}')
        assert stage.bound == ran, f'{chord}, {steps}: the commands {stage.bound} ran, not {ran}'
        stage.ipc('wm', '--unbind', chord)


def launcher(stage):
    def typed():
        stage.forget()
        stage.key(48)
        stage.settle()
        got = [name for name, events in stage.news().items() if 'key 48 1' in events]
        stage.forget()
        return got
    stage.do('d: open d; ipc scratchpad move pad; h: open h; node h -w HEADLESS-1/away')
    first, second = 'bar: layer bar top 32 exclusive', 'card: layer card overlay 32 exclusive'
    for requests, want in LAUNCHER:
        # The last request counts until no layer has the keyboard, whichever had it then
        for opened, closed in ((f'{first}; {requests}', ['bar']), (f'{first}; {requests}; {second}', ['bar', 'card']),
                               (f'{first}; {second}; {requests}', ['card', 'bar'])):
            stage.do(f'ipc rule -r all; ipc subspace -f HEADLESS-1/home; node b -f; {opened}')
            for number, layer in enumerate(closed):
                got, top = typed(), 'card' if 'card' in closed[number:] else 'bar'
                assert got == [top], f'{opened}, before {layer} of {closed} closes: {got} has the keyboard, not {top}'
                stage.do(f'{layer}: close {layer}')
            got = typed()
            assert got == [want][:want is not None], f'{opened}, close {closed}: {got} has the keyboard, not {want}'
            stream = Stream(stage)
            stream.apply()
            stream.close()
            shown = any(w['visible'] for w in stream.windows.values() if w['app_id'] == 'd')
            assert shown == (want == 'd'), f'{opened}, close {closed}: the scratchpad window is {"" if shown else "not "}visible'
            if 't' in stage.windows():
                stage.do('t: close t')
    # A window that gets the keyboard ends the wait: the next launcher does not bring the old request back.
    stage.do(f'ipc subspace -f HEADLESS-1/home; node b -f; {first}; node h -f; bar: layer bar top 32 demand; '
             'ipc scratchpad toggle pad; bar: close bar')
    assert typed() == ['d'], 'the scratchpad did not get the keyboard'
    stage.do(f'{first}; bar: close bar')
    assert (got := typed()) == ['b'], f'{got} has the keyboard after the next launcher, not b'


def keyboard():
    slow = '{duration_ms = 60000, tracks = {"opacity"}}'
    with Stage(WORKSPACES + f'animation("minute", {{open = {slow}, close = {slow}}})\n'
               'bind("F10", function() shale.run("overview", "toggle") end)\n') as stage:
        three(stage, 'pointer', 'keyboard')
        for name in ('bar', 'card', 't', 'd', 'h'):
            stage.start(name, 'pointer', 'keyboard', *(['touch'] if name == 'card' else []))
        stage.named['hand'] = stage.hand
        run(stage, [row for row in KEYBOARD if FAKES or 'fake ' not in row[1]])
        releases(stage)
        launcher(stage)
        stage.do('ipc wm --bind b -- /no/such/program; key 48')
        stage.do('ipc wm --bind b -- sh -c no-such-terminal; key 48')
        for reason in 'cannot run /no/such/program', 'program not found: no-such-terminal':
            stage.until(lambda reason=reason: reason in stage.log.read_text(errors='replace'), f'the log to say: {reason}')


# --- settings: what each device of fake_libinput.c has in effect. A step is the new init.lua, a list for shalec or
# steps for the stage. Then come the settings that changed, or the error of the command.
PAD, MOUSE = 'type:touchpad', 'fake mouse'
SETTINGS = [
    ('a global setting is for each device that has it', ['config', 'input.natural_scroll', 'true'],
     {'fake touchpad': {'natural_scroll': True}, 'fake mouse': {'natural_scroll': True}}),
    ('a type wins over it', ['config', '-i', PAD, 'input.natural_scroll', 'false'],
     {'fake touchpad': {'natural_scroll': False}}),
    ('a name wins over the type', ['config', '-i', 'fake touchpad', 'input.natural_scroll', 'on'],
     {'fake touchpad': {'natural_scroll': True}}),
    ('empty is the default of the device', ['config', '-i', 'fake touchpad', 'input.natural_scroll', ''],
     {'fake touchpad': {'natural_scroll': False}}),
    ('the global one again', ['config', 'input.natural_scroll', ''], {'fake mouse': {'natural_scroll': False}}),
    ('a file with each option',
     'input("type:touchpad", {tap_to_click = false, drag_lock = true, natural_scroll = true, left_handed = true, '
     'accel_speed = -0.5, accel_profile = "flat", scroll_method = "edge", scroll_speed = 0.5, '
     'click_method = "clickfinger", middle_emulation = true, disable_while_typing = false})\n'
     'input("fake mouse", {accel_speed = 0.25, scroll_method = "on_button_down"})',
     {'fake touchpad': {'tap_to_click': False, 'drag_lock': True, 'left_handed': True,
                        'accel_speed': -0.5, 'accel_profile': 'flat', 'scroll_method': 'edge', 'scroll_speed': 0.5,
                        'click_method': 'clickfinger', 'middle_emulation': True, 'disable_while_typing': False},
      'fake mouse': {'accel_speed': 0.25, 'scroll_method': 'on_button_down'}}),
    ('a device that comes back gets them', 'fake mouse unplug; fake mouse plug', {}),
    ('a line that goes', 'input("type:touchpad", {tap_to_click = false, scroll_speed = 0.5, scroll_method = "none"})',
     {'fake touchpad': {'drag_lock': False, 'left_handed': False, 'accel_speed': 0,
                        'accel_profile': 'adaptive', 'scroll_method': 'none', 'click_method': 'button_areas',
                        'middle_emulation': False, 'disable_while_typing': True},
      'fake mouse': {'accel_speed': 0, 'scroll_method': 'none'}}),
    ('a bad option keeps its live value, and the others change',
     'input("type:touchpad", {tap_to_click = "maybe", scroll_method = "edge", no_such = 1, scroll_speed = 0.5})',
     {'fake touchpad': {'scroll_method': 'edge'}}),
    ('a bad call keeps all of them', 'input("type:touchpad", "flat")', {}),
    ('a type that does not exist', ['config', '-i', 'type:trackpad', 'input.tap_to_click', 'true'],
     "invalid value 'trackpad' for type, not one of: "),
    ('a setting that is not for one device', ['config', '-i', PAD, 'input.tablet_monitor', 'DP-1'],
     "'input.tablet_monitor' is not a setting of one device"),
    ('nor is a setting of something else', ['config', '-i', PAD, 'outer_gap', '4'],
     "'outer_gap' is not a setting of one device"),
]
LACKS = "'fake mouse' does not support "


def settings():
    with Stage('config("focus_follows_pointer", true)') as stage:
        def devices():
            return {d['name']: d for d in json.loads(stage.ipc('query', '--devices'))}

        def save(text):
            (stage.path/'config/shale/init.lua').write_text(text)
            stage.signal(signal.SIGUSR1)

        def reports():
            return [line.split(LACKS)[1] for line in stage.log.read_text().splitlines() if LACKS in line]
        stage.fake('mouse plug')
        got = devices()
        assert [got[f'fake {name}']['type'] for name in ('panel', 'tablet', 'pad', 'touchpad', 'mouse')] == [
            'touch', 'tablet', 'tablet_pad', 'touchpad', 'pointer'], got
        assert got['fake touchpad']['settings']['tap_to_click'] is True, 'the default of shale'
        assert 'tap_to_click' not in got['fake mouse']['settings'], got['fake mouse']
        for what, step, want in SETTINGS:
            before = devices()
            if isinstance(step, list):
                try:
                    stage.ipc(*step)
                except Failed as error:
                    assert isinstance(want, str) and want in str(error), f'{what}: {error}'
                    want = {}
            elif 'input(' in step:
                save(step)
            else:
                stage.do(step)
            assert isinstance(want, dict), f'{what}: no error'
            now = devices()
            got = {name: {key: value for key, value in d['settings'].items() if before[name]['settings'][key] != value}
                   for name, d in now.items()}
            assert {name: changed for name, changed in got.items() if changed} == want, f'{what}: {got}, not {want}'
        # The answer for a device is the setting that wins
        for match, value in (('fake touchpad', 'edge'), (PAD, 'edge'), (MOUSE, ''), ('not there', '')):
            assert stage.ipc('config', '-i', match, 'input.scroll_method').strip() == value, match

        # An option that the device lacks is told once, and stays in the answer of the query.
        assert reports() == [] and now[MOUSE]['unsupported'] == [], (reports(), now[MOUSE])
        for comment in ('-- one', '-- two'):
            save(f'input("fake mouse", {{drag_lock = true, scroll_method = "edge"}}) {comment}')
        assert sorted(reports()) == ['input.drag_lock = true', 'input.scroll_method = edge'], reports()
        assert devices()[MOUSE]['unsupported'] == ['drag_lock', 'scroll_method']
        save('')
        assert devices()[MOUSE]['unsupported'] == []

        # The speed of the scroll is for each device
        stage.open('a', 'pointer')
        stage.do('to a 30 30; forget')
        save('input("type:pointer", {scroll_speed = 2})\ninput("type:touchpad", {scroll_speed = 0.5})')
        stage.do('fake mouse scroll 10; fake touchpad scroll 10')
        stage.expect('scroll', a='scroll 20; scroll 5')
        stage.do('fake mouse unplug')
        assert MOUSE not in devices()


# --- dialogs: a scratchpad window shows while one of its dialogs has the keyboard, and they go and come with it.
# The steps, who has the focus then, and which of the family show; ! is one that is hidden and urgent. The panel is above the bar. MODAL: the modal dialog, or else the window.
# KEPT: a modal dialog had the keyboard and so all stay, else none.
ALL, MODAL, KEPT = 'dialog pad second', 'dialog, if modal', 'all, if modal'
FAMILY = [
    ('toggled', 'ipc scratchpad toggle pad', 'pad', 'pad'),
    ('a dialog opens', 'pad: open dialog {kind} pad; above', 'dialog', 'dialog pad'),
    ('a dialog of the dialog', 'pad: open second child dialog', 'second', ALL),
    ('hidden', 'ipc scratchpad hide pad', 'a', ''),
    ('back, and the focus where it was', 'ipc scratchpad toggle pad; above', 'second', ALL),
    ('a toggle from a dialog hides', 'ipc scratchpad toggle pad', 'a', ''),
    ('and back', 'ipc scratchpad toggle pad', 'second', ALL),
    ('hidden from the window itself', 'move 340 300; press; release; ipc scratchpad toggle pad', 'a', ''),
    ('back to the window', 'ipc scratchpad toggle pad', MODAL, ALL),
    ('the focus moves in the family', 'node second -f; node dialog -f', 'dialog', ALL),
    ('and to the window', 'move 340 300; press; release', MODAL, ALL),
    ('a click on a bar', 'node second -f; move 100 50; press; release', 'second', ALL),
    ('a click on a panel that takes the keyboard', 'move 100 10; press; release', None, ALL),
    ('the same, from the window', 'move 340 300; press; release; move 100 10; press; release', None, ALL),
    ('a launcher takes the keyboard of the window', 'move 340 300; press; release; bars: layer menu top 32 exclusive', None, KEPT),
    ('a dialog that the user hides stays hidden',
     'bars: close menu; node dialog -f; node second -g minimized=on; ipc scratchpad hide pad; ipc scratchpad toggle pad', 'dialog', 'dialog pad'),
    ('another window gets the focus', 'node second -f; node b -f', 'b', ''),
    ('back after another window', 'ipc scratchpad toggle pad', 'second', ALL),
    ('another scratchpad', 'forget; ipc scratchpad toggle other', 'other', ''),
    ('back after another scratchpad', 'ipc scratchpad toggle pad', 'second', ALL),
    ('a dialog opens while it is hidden', 'ipc scratchpad hide pad; node a -f; pad: open late child pad', 'a', 'late!'),
    ('it comes with the others', 'ipc scratchpad toggle pad', 'second', 'dialog late pad second'),
    ('a hidden dialog gets the focus', 'pad: close late; ipc scratchpad hide pad; node second -f', 'second', ALL),
    ('a hidden dialog asks for the focus', 'ipc scratchpad hide pad; node a -f; pad: activate second', 'a', 'second!'),
    ('and a rule allows it', 'ipc rule -a second activation=focus; pad: activate second', 'second', ALL),
    ('on the other monitor', 'ipc rule -r all; ipc scratchpad hide pad; ipc monitor HEADLESS-2 -f; ipc scratchpad toggle pad', 'second', ALL),
    ('and on the first one', 'ipc scratchpad hide pad; ipc monitor HEADLESS-1 -f; node a -f; ipc scratchpad toggle pad', 'second', ALL),
    ('the dialog of the dialog closes', 'pad: close second', 'dialog', 'dialog pad'),
    ('the dialog closes', 'pad: close dialog', 'pad', 'pad'),
    # A portal takes the parent away right before it closes its dialog.
    ('a dialog loses its parent and closes', 'pad: open portal {kind} pad; pad: parent portal; pad: close portal', 'pad', 'pad'),
    ('the window closes while it is hidden: its dialog is no longer one',
     'pad: open dialog {kind} pad; ipc scratchpad hide pad; pad: close pad', 'a', 'dialog'),
    ('a dialog of a tile loses its parent and closes', 'a: open portal child a; node b -f; node portal -f; a: parent portal; a: close portal',
     'a', 'dialog'),
    ('it was no dialog for a while', 'a: open portal child a; node b -f; node portal -f; a: parent portal; key 30; a: close portal',
     'b', 'dialog'),
]


def dialogs(program, kind):
    with Stage() as stage:
        stage.x11_display()
        three(stage, 'keyboard')
        stage.start('bars')
        stage.do('ipc monitor HEADLESS-1 -f; bars: layer bar top 32; bars: layer panel top 32 demand')
        stage.start('other')
        stage.do('other: open other; node other -f; ipc scratchpad move other')
        wrong = []
        pad = stage.start('pad', *(['pointer'] if program[0] == 'W' else []), program=program)

        def state():
            stream = Stream(stage)
            stream.apply()
            stream.close()
            names = {int(key): w['app_id'] for key, w in stream.windows.items()}
            family = {w['app_id'] + '!' * (not w['visible']): w for w in stream.windows.values()
                      if w['app_id'] not in ('a', 'b', 's', 'other') and (w['visible'] or 'urgent' in w['flags'])}
            # A window of the scratchpad has no monitor: it shows on the focused one, and so must its dialogs.
            monitors = {'the focus': stream.focus['monitor']} | {name: w['monitor'] for name, w in family.items() if w['monitor']}
            away = [name for name, there in monitors.items() if stream.monitors[str(there)]['name'] != monitor]
            return names.get(stream.focus['window']), ' '.join(sorted(family)), away

        def above():
            stage.forget()
            stage.do('to dialog 60 60; press; release')
            stage.until(lambda: any(e.startswith('press') for e in pad.events), 'a press')
            if any(e.startswith('press pad') for e in pad.events):
                wrong.append(f'the dialog is not above its window: {pad.events}')

        stage.do('ipc monitor HEADLESS-1 -f; node a -f; pad: open pad; node pad -f; ipc scratchpad move pad; node a -f')
        if program[0] == 'X':  # it draws later, and a press on a place that it has not drawn goes to the window below
            below = stage.look('HEADLESS-1', 330, 290, 20, 20)
            stage.do('ipc scratchpad toggle pad')
            stage.until(lambda: stage.look('HEADLESS-1', 330, 290, 20, 20) != below, 'the first picture of the window')
            stage.do('ipc scratchpad hide pad')
        monitor = 'HEADLESS-1'
        for what, steps, focus, shown in FAMILY:
            if program[0] == 'X' and 'pad: parent' in steps:
                continue
            shown = (ALL if kind == 'modal' else '') if shown == KEPT else shown
            want = (('dialog' if kind == 'modal' else 'pad') if focus == MODAL else focus, shown, [])
            steps, *look = steps.split('; above')
            monitor = ([word for word in steps.split() if word.startswith('HEADLESS')] or [monitor])[-1]
            stage.do(steps.format(kind=kind))
            end = time.monotonic() + 2  # X11 clients hear of the focus later
            while (got := state()) != want and time.monotonic() < end:
                stage.settle()
            got = state()  # one look can take that time
            if got != want:
                wrong.append(f'{what}: (focus, shown, on another monitor) is {got}, not {want}')
            if what == 'hidden':  # the Overview has no card for a window of the scratchpad, nor for its dialogs
                stage.do('ipc overview open')
                stream = Stream(stage)
                stream.apply()
                stream.close()
                cards = sorted(stream.windows[id]['app_id'] for id in stream.cards)
                if cards != ['a', 'b', 's']:
                    wrong.append(f'the cards are {cards}')
                stage.do('ipc overview close')
            if focus == 'other':
                stage.settle()
                if 'focus a' in stage.named['a'].events:
                    wrong.append(f'{what}: the tile gets the keyboard on the way')
            if look:
                above()
                stage.do(f'node {focus} -f')
        assert not wrong, '\n'.join(wrong)


# --- triggers: a binding of a button, of a scroll and of a switch. The combo, the steps, what a gets, and how often
# the command runs. A wheel moves 15 and 120 for each step.
SUPER_DOWN, SUPER_UP = 'hand: modifiers 64', 'hand: modifiers 0'
UP, DOWN = 'fake mouse scroll -15 -120', 'fake mouse scroll 15 120'
TRIGGERS = [
    ('super+button_right', f'{SUPER_DOWN}; press 273; release 273; {SUPER_UP}', '', 1),
    ('super+button_right', 'press 273; release 273', 'press 273; release 273', 0),
    ('button_side', 'press 275; release 275; press; release', 'press; release', 1),
    ('~button_side', 'press 275; release 275', 'press 275; release 275', 1),
    ('@button_side', 'press 275; release 275', '', 1),
    ('super+button_left', f'{SUPER_DOWN}; press; {SUPER_UP}; release', '', 1),  # wins over the move of the window
    ('button_side', 'press; press 275; release; release 275', 'press; release', 1),
    ('button_side', 'press 275; ipc wm --unbind button_side; release 275', '', 1),  # the press was not for a window
    ('super+w;button_side', f'{CHAIN}; press 275; release 275; press 275; release 275', 'press 275; release 275', 1),
    ('super+w;e', f'{CHAIN}; press; release; key 18', 'press; release', 1),  # a click is no part of the chain
    ('button_side', 'ipc overview open; press 275; release 275; ipc overview close', 'leave; enter 50 50', 0),
    ('button_side', 'hand: lock; heard hand locked; press 275; release 275; hand: unlock', 'leave; enter 50 50', 0),
    ('super+scroll_up', f'{SUPER_DOWN}; {UP}; {UP}; {DOWN}; {SUPER_UP}; {UP}', 'scroll 15; scroll -15', 2),
    ('super+scroll_down', f'{SUPER_DOWN}; {DOWN}; {SUPER_UP}', '', 1),
    ('super+scroll_left', f'{SUPER_DOWN}; fake mouse hscroll -15 -120; {UP}; {SUPER_UP}', 'scroll -15', 1),
    ('scroll_right', 'fake mouse hscroll 15 120', '', 1),
    ('scroll_down', 'fake mouse scroll 7.5 60; fake mouse scroll 7.5 60', '', 1),  # a wheel with fine steps
    ('scroll_down', 'fake mouse scroll 45 360', '', 3),
    # The fingers: one step for each 40, and the rest of the movement goes to no window
    ('super+scroll_down', f'{SUPER_DOWN}; fake touchpad scroll 25; fake touchpad scroll 25; {SUPER_UP}; '
     'fake touchpad scroll 25; fake touchpad scroll 0; fake touchpad scroll 5', 'scroll-stop; scroll 5', 1),
    ('super+scroll_down', f'fake touchpad scroll 10; {SUPER_DOWN}; fake touchpad scroll 45; fake touchpad scroll 0; {SUPER_UP}',
     'scroll 10; scroll-stop', 1),
    ('lid_close', 'fake lid on; fake lid off', '', 1),
    ('lid_open', 'fake lid on; fake lid off', '', 1),
    ('tablet_mode_on', 'fake lid on; fake tablet_mode on; fake tablet_mode off', '', 1),
    ('tablet_mode_off', 'fake lid off; fake tablet_mode on; fake tablet_mode off', '', 1),
    ('lid_close', 'hand: lock; heard hand locked; fake lid on; hand: unlock', 'leave; enter 50 50', 1),
]
REFUSED = [('super+button_9', "unknown keysym 'button_9'"), ('super+lid_close', "'lid_close' stands alone"),
           ('super+w;lid_open', "'lid_open' stands alone"), ('@scroll_up', "'scroll_up' takes no ~ or @"),
           ('~scroll_up', "'scroll_up' takes no ~ or @")]


def triggers():
    with Stage('config("bindings.repeat_delay_ms", 1)') as stage:
        three(stage, 'pointer')
        stage.named['hand'] = stage.hand
        stage.fake('mouse plug')
        for combo, why in REFUSED:
            try:
                stage.ipc('wm', '--bind', combo, '--', 'true')
                raise AssertionError(f'{combo} is not refused')
            except Failed as error:
                assert why in str(error), f'{combo}: {error}'
        ran = []
        stage.ipc('wm', '--bind', 'F12', '--repeat-delay', '0', '--', 'sh', '-c', 'echo end >$BOUND')
        for number, (combo, steps, want, times) in enumerate(TRIGGERS):
            stage.do('to a 50 50; forget')
            repeat = [] if combo.startswith(('scroll', 'super+scroll')) else ['--repeat-delay', '0']
            stage.ipc('wm', '--bind', combo, *repeat, '--', 'sh', '-c', f'echo {number} >$BOUND')
            stage.do(steps)
            stage.expect(f'{combo}, {steps}', a=want, hand='locked' if 'locked' in steps else '')
            ran += [b'%d' % number] * times
            stage.wait(lambda: len(stage.bound) >= len(ran), f'the command of {combo}, {steps}')
            stage.key(88)
            ran.append(b'end')
            stage.wait(lambda: len(stage.bound) >= len(ran), f'the end of {combo}, {steps}: {stage.bound}')
            assert sorted(stage.bound) == sorted(ran), f'{combo}, {steps}: {stage.bound}, not {ran}'
            if 'unbind' not in steps:
                stage.ipc('wm', '--unbind', combo)
        stage.do('fake unplug')


# --- gestures: what a gesture() takes and what goes on to the window. The steps, what a gets, and what runs
def swipe(dx, dy, fingers=3, end='end'):
    return f'fake swipe begin {fingers}; fake swipe update {dx} {dy}; fake swipe update {dx} {dy}; fake swipe {end}'


def pinch(scale, fingers=2):
    return f'fake pinch begin {fingers}; fake pinch update 1 0 {scale}; fake pinch end'


GESTURES = [
    ('to the left', swipe(-60, 5), '', 'left'),
    ('once, also when it goes on', f'{swipe(-60, 5).removesuffix("; fake swipe end")}; fake swipe update -200 0; fake swipe end',
     '', 'left'),
    ('a short one does nothing', swipe(-20, 5), '', ''),
    ('nor a short one that is cancelled', swipe(20, 5, end='cancel'), '', ''),
    ('another direction is for the window, with all of its movement', swipe(5, 60),
     'swipe 3; swipe-by 10 120; swipe-end', ''),
    ('also a short one', swipe(1, 10), 'swipe 3; swipe-by 2 20; swipe-end', ''),
    ('and the rest of it', f'{swipe(5, 60).removesuffix("; fake swipe end")}; fake swipe update 1 2; fake swipe end',
     'swipe 3; swipe-by 10 120; swipe-by 1 2; swipe-end', ''),
    ('another number of fingers too, at once', swipe(-60, 5, fingers=4),
     'swipe 4; swipe-by -60 5; swipe-by -60 5; swipe-end', ''),
    ('fingers together', pinch(.7), '', 'in'),
    ('fingers apart are for the window', pinch(1.5), 'pinch 2; pinch-by 1 0 1.5 30; pinch-end', ''),
    ('a hold is for the window', 'fake hold begin; fake hold end', 'hold 3; hold-end', ''),
    ('a function', swipe(60, 5), '', 'right'),
    ('in the overview', f'ipc overview open; {swipe(-60, 5)}; ipc overview close', 'leave; enter 30 30', 'left'),
    ('not in a locked session', f'hand: lock; heard hand locked; {swipe(-60, 5)}; hand: unlock', 'leave; enter 30 30', ''),
    ('nor when the lock comes in it',
     'fake swipe begin; fake swipe update -60 5; hand: lock; heard hand locked; fake swipe update -60 5; '
     'hand: unlock; fake swipe update -60 5; fake swipe end', 'leave; enter 30 30', ''),
    ('nor while the pointer moves a window', f'{SUPER_DOWN}; press; {swipe(-60, 5)}; release; {SUPER_UP}', None, ''),
    ('one over IPC', f'ipc wm --bind swipe:3:down -- sh -c $SAY_DOWN; {swipe(5, 60)}', '', 'down'),
    ('and without it', f'ipc wm --unbind swipe:3:down; {swipe(5, 60)}', 'swipe 3; swipe-by 10 120; swipe-end', ''),
]


def gestures():
    lines = '\n'.join(f'gesture("{name}", {action})' for name, action in (
        ('swipe:3:left', '"echo left >$BOUND"'), ('pinch:2:in', '"echo in >$BOUND"'),
        ('swipe:3:right', 'function() shale.spawn("echo right >$BOUND") end')))
    with Stage(lines + '\nbind("F12", "echo end >$BOUND")') as stage:
        three(stage, 'pointer', 'gestures')
        stage.named['hand'] = stage.hand
        def keys():
            return [b['keys'] for b in json.loads(stage.ipc('wm', '--binds')) if b['keys'] != 'super+Tab']
        assert keys() == ['swipe:3:left', 'pinch:2:in', 'swipe:3:right', 'F12']
        ran = []
        for what, steps, want, runs in GESTURES:
            stage.do('to a 30 30; forget')
            if '$SAY_DOWN' in steps:
                stage.ipc('wm', '--bind', 'swipe:3:down', '--', 'sh', '-c', 'echo down >$BOUND')
                steps = steps.split('; ', 1)[1]
            stage.do(steps)
            if want is not None:
                stage.expect(what, a=want, hand='locked' if 'locked' in steps else '')
            ran += [runs.encode()] if runs else []
            stage.wait(lambda: len(stage.bound) >= len(ran), f'the command of: {what}')
            stage.key(88)
            ran.append(b'end')
            stage.wait(lambda: len(stage.bound) >= len(ran), f'the end of: {what}')
            assert stage.bound == ran, f'{what}: {stage.bound}, not {ran}'
        # A gesture or a button can turn the monitors off: its end does not wake them, and the next input does.
        stage.ipc('config', 'idle.power_fade_ms', '0')
        for bind, begin, end in (('swipe:3:up', 'fake swipe begin; fake swipe update 0 -100', 'fake swipe update 0 -10; fake swipe end'),
                                 ('button_side', 'press 275', 'release 275')):
            stage.ipc('wm', '--bind', bind, '--', 'shalec', 'monitor', 'all', '--awake', 'false')
            for steps, lit in (begin, False), (end, False), ('to a 40 40; to a 30 30', True):
                stage.do(steps)
                assert [m['awake'] for m in stage.state().monitors.values()] == [lit] * len(stage.state().monitors), (bind, steps)
            stage.ipc('wm', '--unbind', bind)
        # A name that is none is an error of the config, and the others stay.
        for bad in ('swipe:2:left', 'swipe:3:in', 'pinch:3:left', 'hold:3', 'F11'):
            (stage.path/'config/shale/init.lua').write_text(f'gesture("{bad}", "true")\ngesture("swipe:4:up", "true")')
            stage.signal(signal.SIGUSR1)
            errors = stage.config_errors()
            assert len(errors) == 1 and f"gesture('{bad}'): no such gesture" in errors[0], errors
            assert keys() == ['swipe:4:up'], bad


# --- changes: what the pointer or the client does to the window under the pointer
CHANGES = [
    ('two windows swap by the pointer',
     'to a 320 360; hand: modifiers 64; press; to b 100 300; to b 320 360; release; hand: modifiers 0; rest; '
     'press; release',
     {'a': 'motion 320 360; leave; enter 320 360; press; release'}),
    ('a floating window', 'f: open f; node f -t floating; rest; to f 50 50', None),
    ('it closes', 'f: close f; settle; press; release', {'b': 'enter 370 194; press; release', 'f': 'closed'}),
    ('the overview', 'ipc overview open; ipc overview close', {'b': 'leave; enter 370 194'}),
    ('a click after it', 'press; release', {'b': 'press; release'}),
    ('to b', 'to b 60 360', None),
    ('a change behind the overview', 'ipc overview open; node b -r 0.8; rest; ipc overview close',
     {'b': 'leave; enter 60 360'}),
    ('a click after it too', 'press; release', {'b': 'press; release'}),
    ('a new float', 'node b -r 0.5; f: open f; node f -t floating; to f 100 100', None),
    ('the client resizes it', 'press; f: resize f; pointer_by -40 -30; where f; release; rest; press; release',
     {'f': 'press; at 320 144; release; motion 60 70; press; release'}),
    ('it maximizes', 'f: maximize f; rest; press; release', {'f': 'motion 380 214; press; release'}),
    ('it restores', 'f: restore f; rest; press; release', {'f': 'motion 60 70; press; release'}),
]


def changes():
    with Stage() as stage:
        three(stage, 'pointer')
        stage.named['hand'] = stage.hand
        stage.start('f', 'pointer')
        run(stage, CHANGES)


# --- fades: what fades out takes no input. The fade lasts longer than the test
def fades():
    with Stage(WORKSPACES + 'animation("slide", {hide = {duration_ms = 0}, show = {duration_ms = 600000, offset_dx = 60, '
               'tracks = {"opacity", "scale", "offset"}}})\n'
               'animation("slow", {hide = {duration_ms = 600000}, show = {duration_ms = 0}, '
               'close = {duration_ms = 600000}})\n'
               'animation("leaves", {hide = {duration_ms = 1}, show = {duration_ms = 0}})\n') as stage:
        three(stage, 'pointer', 'keyboard')
        for name in 'ed':
            stage.start(name, 'pointer', 'keyboard')
        stage.do('ipc subspace -f reuse; d: open d; ipc subspace -f side; s: popup menu s 100 100 60 60')
        for new, there in (('void', None), ('reuse', 'd')):
            for place in ('600 300', '120 120'):  # in the window, and in its popup
                for act in ('move', 'press; release'):
                    stage.do(f'{policy()}; ipc config animation.profile none; ipc subspace -f side; '
                             f'to s {place if act != "move" else "20 20"}; {policy(FFP)}; '
                             'ipc config animation.profile slow')
                    x, y = stage.at('s', *map(int, place.split()))
                    stage.do(f'ipc subspace -f {new}')
                    stage.forget()
                    stage.do(act if act != 'move' else f'move {x} {y}')
                    stage.settle()
                    what = f'{act} over {place} that fades out to {new}'
                    got = {name: events for name, events in stage.news().items() if name != 'd'}
                    assert not got, f'{what}: {got}'
                    assert stage.focused() == there, f'{what}: the focus is on {stage.focused()}'
        # A subspace slides in: a click is for its window, not for the one that leaves
        stage.do('ipc config animation.profile none; ipc subspace -f side; to s 600 300; ipc subspace -f reuse; '
                 'node d -t floating; ipc subspace -f side; ipc config animation.profile slide; forget; ipc subspace -f reuse; '
                 'press; release')
        stage.settle()
        pressed = [name for name, events in stage.news().items() if 'press' in events]
        assert pressed == ['d'], f'the click in a slide goes to {pressed}'
        # A hide makes the window smaller. After it the window has its size and its place again, on its card too, and also
        # when no animation shows it.
        stage.do('ipc config animation.profile none; ipc subspace -f side; ipc subspace -f reuse; rest; move 100 60; '
                 'd: blink d; ipc config animation.profile leaves; ipc subspace -f void')
        x, y = stage.at('d', 1, 1)
        corner = lambda: stage.look('HEADLESS-2', x - 1280, y, 8, 8)  # noqa: E731
        stage.until(lambda: corner() == BLACK, 'the end of the hide')
        stage.do('ipc config overview.min_scale .3; ipc overview open')
        stream = Stream(stage)
        stream.apply()
        stream.close()
        card, = [card['box'] for id, card in stream.cards.items() if stream.windows[id]['app_id'] == 'd']
        size = card['width'] / stage.windows()['d']['box']['width']  # 8x16 white pixels are at 40, 40 of the window
        mark = (*(round(place) for place in (card['x'] - 1280 + 40 * size + 1, card['y'] + 40 * size + 1)), 1, 3)
        stage.until(lambda: stage.look('HEADLESS-2', *mark) == WHITE, lambda: f'the card with the whole window, on {card}')
        stage.do('ipc overview close')
        stage.do('ipc subspace -f reuse')
        stage.until(lambda: corner() == GREY, 'the window to be at its place')
        stage.forget()
        # A closed window that fades out over another one
        stage.do('ipc config animation.profile none; ipc subspace -f side; ipc monitor HEADLESS-1 -f; e: open e; node e -t floating; '
                 'node a -f; to a 100 100; ipc config animation.profile slow; e: close e; node a -f')
        stage.forget()
        stage.do('to s 640 360')
        stage.expect('a motion over a closed window that fades out', a='leave; unfocus', s='enter 640 360; focus')


# --- slides: hover, click and the place in a window go by where it comes to rest. The slide lasts longer than the test
SLIDES = [  # q was the right half, and floats in the middle: only the float, both places, only the old place
    ((500, 360), 'q'), ((800, 360), 'q'), ((1100, 60), 'p')]


def slides():
    still = ', '.join(f'{kind} = {{duration_ms = 0}}' for kind in ('open', 'show', 'hide', 'close'))
    with Stage(f'config("focus_follows_pointer", true)\nanimation("slow", {{geometry = {{duration_ms = 600000}}, {still}}})\n'
               'animation("grow", {open = {duration_ms = 100000000, curve = "linear", tracks = {"scale"}, scale_from = 0.5}})\n'
               'config("animation.layer.half", "grow")\n'
               'animation("open", {open = {duration_ms = 1500, curve = "linear", tracks = {"scale"}, scale_from = 0.5}})\n'
               'config("animation.layer.opening", "open")\n') as stage:
        stage.x11_display()
        stage.open('p', 'pointer')
        stage.start('bar', 'pointer')
        for program, clicked in (('WAYLAND_CLIENT_BIN', 'enter {0}; focus; press; release'),
                                 ('X11_TEST_CLIENT_BIN', 'focus; press {0}; release {0}')):
            wayland = program == 'WAYLAND_CLIENT_BIN'
            stage.open('q', program=program)('listen', *['pointer', 'keyboard'] * wayland)
            # And the pointer can be there before X has moved the window
            for (place, name), late in [(row, False) for row in SLIDES] + [(row, True) for row in SLIDES[:2] if not wayland]:
                what = f'{program} at {place}{", X is late" * late}'
                stage.do('node q -f; ipc config animation.profile none; node q -t tiled; rest; forget; move 100 60; node p -f; '
                         'heard q unfocus q; ipc config animation.profile slow; forget')
                to = 'move %d %d' % place
                stage.do(f'x stop; node q -t floating; {to}; x go' if late else f'node q -t floating; settle; forget; {to}')  # it draws no new size before the end
                assert stage.focused() == name, f'{what}: the focus is on {stage.focused()}'
                stage.do('heard q focus q; press; release' if name == 'q' else 'press; release')
                x, y = stage.at(name, 0, 0)
                at = f'{place[0] - x} {place[1] - y}'
                stage.expect(f'a click, {what}', **(
                    {'p': 'leave', 'q': clicked.format(at)} if name == 'q' else {'p': f'motion {at}; press; release'}))
                assert stage.focused() == name, f'{what}: the click gives the focus to {stage.focused()}'
            # The menu of a panel stays above a window that becomes fullscreen
            stage.do('move 2000 300; bar: layer bar overlay 32; bar: popup menu bar 292 8 100 60; '
                     'node p -f; node q -f; heard q focus q; node q -t fullscreen; settle; forget; move 300 16; press; release')
            stage.expect(f'the menu of a panel, {program}', bar='enter menu 8 8; press menu; release menu')
            stage.do('ipc config animation.profile none; bar: close menu; bar: close bar; q: close q; move 100 60; forget')
        # A bar that opens is at half its size. New content of it, or of its popup, moves no point before the next frame
        stage.do('move 2000 300; bar: layer half top 200; bar: popup tip half 100 100 100 60; heard bar mapped tip; forget')
        for name, place, at in (('half', '600 75', '560 50'), ('tip', '390 110', '40 20')):
            for drawn in ('', f'bar: draw {name}; ') * 3:
                stage.do(f'{drawn}move {place}; move 2000 300')
                stage.settle()
                got = [event for event in stage.named['bar'].events if not event.startswith('frame')]
                assert got == [f'enter {name} {at}', f'leave {name}'], f'{drawn}the pointer at {place}: {got}'
                stage.forget()
        # The pointer moves such a bar between two frames, and its popup goes along: else the model check ends shale.
        stage.do('bar: layer opening top 200; bar: popup menu opening 100 100 100 60; heard bar mapped menu')
        for _ in range(100):
            stage.do('move 600 75; move 2000 300')


def undrawn():
    """A press in the box of a window that has not drawn there yet is for this window, not for the one below. What is on
    top there gets it: a float, or a panel over the scratchpad."""
    with Stage('config("focus_follows_pointer", true)\n') as stage:
        stage.x11_display()
        stage.open('below', 'pointer')
        wrong = []
        programs = 'WAYLAND_CLIENT_BIN', 'X11_TEST_CLIENT_BIN'
        for program, name, top in itertools.product(programs, ('late', 'pad'), (None, 'top')):
            wayland = program == 'WAYLAND_CLIENT_BIN'
            stage.open(name, *['pointer'] * wayland, program=program)
            stage.do(f'node {name} -t floating; node {name} -z right -336 0; node {name} -z bottom 0 -232; rest')  # 304x200
            if name == 'late':
                box = stage.windows()[name]['box']
                x, y, grows = box['x'] + 500, box['y'] + 180, f'node {name} -z right 300 0'
            else:
                x, y, grows = 940, 520, 'ipc scratchpad move pad; ipc scratchpad toggle pad'  # its box is 320 180 640 360
            if top and name == 'late':
                stage.open('top', 'pointer', fixed=True)
                box = stage.windows()['top']['box']
                stage.do(f"node top -v {x - box['x'] - 20} {y - box['y'] - 20}")
            elif top:
                stage.start('top', 'pointer')('layer', 'top', 'overlay', '600')
            stage.forget()
            stage.do(f'{name}: freeze {name}' if wayland else 'x stop')
            stage.do(f'{grows}; move {x} {y}; move {x + 2} {y}; press; release')
            stage.do(f'{name}: thaw {name}' if wayland else 'x go')
            pressed = lambda: [n for n, events in stage.news().items() if 'press' in events]  # noqa: E731
            stage.until(pressed, 'a press')
            if pressed() != [top or name]:
                wrong.append(f'{program} {name}, {top} on top: the press goes to {pressed()}')
            for window in [name] + [top] * bool(top):
                stage.named[window]('close', window)
            stage.until(lambda: list(stage.windows()) == ['below'], 'the end of the windows')
        assert not wrong, '\n'.join(wrong)


def holds():
    with Stage('config("focus_follows_pointer", true)\n') as stage:
        three(stage, 'pointer', 'keyboard', 'selection')
        stage.named['hand'] = stage.hand
        stage.start('bar', 'pointer', 'keyboard')
        run(stage, HOLDS)


def covers():
    with Stage('animation("grow", {open = {duration_ms = 150, curve = "linear", tracks = {"scale"}, scale_from = 0.5}})\n') as stage:
        three(stage, 'pointer')
        stage.start('bar', 'pointer')
        stage.do('to a 100 100; press; release; forget')
        run(stage, COVERS)


def focus():
    with Stage(WORKSPACES) as stage:
        three(stage, 'pointer', 'keyboard')
        for name in ('bar', 't'):
            stage.start(name, 'pointer', 'keyboard')
        stage.named['hand'] = stage.hand
        run(stage, FOCUS)



# --- follow: gestures.follow_fingers. Three fingers pull the next workspace in: the workspaces with the focus one after the
# other, the steps, and the windows that show at the end, the one with the focus first. a is tiled, the others are
# 200x150 in the middle of the monitor. Each list is a test of its own, as they wait for frames most of the time.
FOLLOW = [[
    ('slow, over the half', 'one', 'fingers .2 200; fingers .6 900; picture .6 a b; fake swipe end 1200', 'b s'),
    ('slow, less than the half', 'one', 'fingers .2 200; fingers .4 900; picture .4 a b; fake swipe end 1200', 'a s'),
    ('a window that was sent there', 'one', 'a: open g; node g -w two -t tiled; fingers .5 900; shows 656 10 808080; shows 616 10 808080; '
     'fingers .6 1000; fake swipe end 1200; a: close g', 'b s'),
    ('to the one before', 'two', 'fingers -.2 200; fingers -.6 900; picture -.6 b a; fake swipe end 1200', 'a s'),
    ('on the second monitor', 'two side', 'fingers .3 200; picture .3 s t; fingers .6 900; fake swipe end 1200', 't b'),
    ('and back', 'two shore', 'fingers -.3 200; picture -.3 t s; fingers -.6 900; fake swipe end 1200', 's b'),
    ('short and fast', 'one', 'fingers .05 20; fingers .1 40; fake swipe end 45', 'b s'),
    ('a click right after it', 'one', 'fingers .6 900; fake swipe end 1200; move 640 360; press; release; heard b release b', 'b s'),
], [
    ('the window becomes sticky', 'one', 'fingers .6 900; node b -g sticky=on; is_ b visible True; fake swipe end 1200; '
     'key 57; node b -g sticky=off', 'b s'),
    ('the window goes to the other monitor', 'one', 'fingers .6 900; node b -w side; is_ b visible True; fake swipe end 1200; '
     'node b -w two', 'b s'),
    ('a command focuses a window right after it', 'one', 'fingers .6 900; fake swipe end 1200; node a -f', 'a s'),
    ('a command focuses its workspace', 'one', 'fingers .6 900; fake swipe end 1200; ipc subspace -f one', 'a s'),
    ('a command focuses the other monitor', 'one', 'fingers .6 900; fake swipe end 1200; ipc monitor HEADLESS-2 -f', 's b'),
    ('fast, and then a rest', 'one', 'fingers .05 20; fingers .1 40; fake swipe end 400', 'a s'),
    ('far and back', 'one', 'fingers .8 500; fingers .2 1500; picture .2 a b; fake swipe end 1700', 'a s'),
    ('it draws while it is still beside its monitor', 'one', 'fingers .2 900; b: draw b; edge a -256; fake swipe end 1200', 'a s'),
    ('far, and fast back', 'one', 'fingers .8 500; fingers .7 540; fake swipe end 545', 'a s'),
    ('back over the start', 'two', 'fingers .5 500; fingers -.9 1500; edge b 115; fake swipe end 1700', 'b s'),
    ('the number of fingers changes', 'one', 'fingers .6 900; fake swipe cancel 1200', 'b s'),
    ('none before the first', 'one', 'fingers -.9 900; edge a 115; fake swipe end 910', 'a s'),
    ('one that is not open yet', 'both', 'fingers .6 900; fake swipe end 1200', 'e'),
    ('a window there', 'new', 'f: open f fixed', 'f s'),
    ('none after the last', 'new', 'fingers .9 900; edge f -115; fake swipe end 910', 'f s'),
    ('two at once', 'one', 'fingers .6 900; fake swipe end 1200; begin; fingers .6 900; fake swipe end 1200', 'c s'),
], [
    ('a workspace on both monitors', 'three', 'fingers .6 900; picture .6 c d; shows 2340 340 808080; shows 1900 340 000000; fake swipe end 1200', 'd e'),
    ('and back', 'both', 'fingers -.6 900; picture -.6 d c; fake swipe end 1200', 'c e'),
    ('its popup goes along', 'two', 'b: popup menu b 150 100 100 60; heard b mapped menu; shows 760 400 808080; fingers .2 200; '
     'shows 504 400 808080; shows 760 400 000000; fingers .6 900; fake swipe end 1200', 'c s'),
    ('and is there again', 'three', 'fingers -.6 900; shows 248 400 808080; fake swipe end 1200; settle; '
     'shows 760 400 808080; b: close menu', 'b s'),
    ('another direction', 'one', 'to a 30 30; begin; fake swipe update 2 30 100; fake swipe end 200; heard a swipe-end', 'a s'),
    ('a bind of its own', 'one', 'ipc wm --bind swipe:3:left -- true; fingers .6 900; fake swipe end 1200; '
     'ipc wm --unbind swipe:3:left', 'a s'),
    ('off', 'one', 'to a 30 30; ipc config gestures.follow_fingers false; begin; fingers .6 900; fake swipe end 1200; '
     'heard a swipe-end; ipc config gestures.follow_fingers true', 'a s'),
], [
    ('a lock', 'one', 'fingers .6 900; hand: lock; heard hand locked; fake swipe end 1200; hand: unlock', 'a s'),
    ('the overview', 'one', 'fingers .6 900; ipc overview open; fake swipe end 1200; ipc overview close', 'a s'),
    ('none in the overview', 'one', 'ipc overview open; begin; fingers .6 900; fake swipe end 1200; ipc overview close', 'a s'),
    ('a fullscreen window', 'one', 'node a -t fullscreen; rest; fingers .5 900; shows 624 10 808080; shows 648 10 000000; '
     'shows 1188 340 808080; fingers .6 1000; fake swipe end 1200; key 57; node a -t tiled', 'b s'),
    ('a fullscreen window that is smaller than its monitor', 'two', 'node b -t fullscreen; rest; b: size b 200 150; shows 640 340 808080; '
     'fingers -.6 900; shows 1420 340 000000; shows 1900 340 808080; fake swipe end 1200; key 57; node b -t floating', 'a s'),
    ('a command to another one', 'one', 'fingers .6 900; ipc subspace -f three; fingers .9 950; fake swipe end 1200', 'c s'),
    ('the touchpad goes away', 'one', 'fingers .6 900; fake touchpad unplug; fake touchpad plug', 'b s'),
    ('the window that comes in closes', 'one', 'fingers .6 900; b: close b; heard b closed b; fake swipe end 1200', 's'),
    ('and opens', 'two', 'b: open b fixed', 'b s'),
    ('the window that leaves closes', 'one', 'fingers .6 900; a: close a; heard a closed a; fake swipe end 1200', 'b s'),
    ('a window opens', 'one', 'fingers .6 900; a: open a; fake swipe end 1200', 'b s'),
    ('another monitor goes away', 'one', 'fingers .6 900; monitors SIGHUP 1; fake swipe end 1200; '
     'is_ b visible False; monitors SIGUSR2 2', 'a s'),
    ('its monitor goes away', 'one side', 'fingers .6 900; monitors SIGHUP 1; fake swipe end 1200; '
     'is_ t visible False; monitors SIGUSR2 2', 'a s'),
    ('without an animation', 'one', 'ipc config animation.profile none; fingers .2 200; fingers .6 900; picture .6 a b; '
     'fake swipe end 1200; settle; ipc config animation.profile default', 'b s'),
]]


# animation.workspace_change: a command changes the workspace, and the picture takes 100000 s to follow. The way is slow, fast in the middle and slow.
HALF, REST = 'fake clock 50000; still', 'fake clock 100001'
CHANGE = [[
    ('to the next one', 'one', f'ipc subspace -f two; edge a 0; {HALF}; edge a -640; edge b 640; {REST}; edge b 0', 'b s'),
    ('to the one before', 'two', f'ipc subspace -f one; {HALF}; edge b 640; edge a -640; {REST}; edge a 0', 'a s'),
    ('to a window', 'one', f'node c -f; {HALF}; edge a -640; edge c 640; {REST}', 'c s'),
    ('a second key goes on in the same way, at the same speed', 'one', f'ipc subspace -f two; {HALF}; ipc subspace -f three; edge a -640; edge b 640; '
     f'{HALF}; edge b -560; edge c 720; {REST}; edge c 0', 'c s'),
    ('a second key goes back', 'one', f'ipc subspace -f two; {HALF}; ipc subspace -f one; edge a -640; edge b 640; {HALF}; edge a -320; edge b 960; '
     f'{REST}; edge a 0', 'a s'),
    ('back, and on again', 'one', f'ipc subspace -f two; {HALF}; ipc subspace -f one; ipc subspace -f two; edge a -640; edge b 640; {REST}', 'b s'),
    ('all monitors at once', 'one side', f'ipc subspace -f both; {HALF}; edge a -640; edge d 640; edge s -640; edge e 640; {REST}', 'e d'),
    ('the second key moves only one of them', 'one side', f'ipc subspace -f both; {HALF}; ipc subspace -f HEADLESS-1/one; ipc monitor -f HEADLESS-1; edge a -640; edge d 640; '
     f'edge s -640; edge e 640; {HALF}; edge a -320; edge s -960; edge e 320; {REST}', 'a e'),
    ('from an empty one', 'one new', f'ipc subspace -f two; {HALF}; edge b -640; {REST}', 'b s'),
], [
    ('a click is for the window at its end', 'one', f'ipc subspace -f two; {HALF}; move 640 360; press; release; heard b release b; edge b 0', 'b s'),
    ('a tap', 'one', f'ipc subspace -f two; {HALF}; fake panel HEADLESS-1; fake touch down 7 .5 .5; fake touch up 7; edge b 0', 'b s'),
    ('a pen', 'one', f'ipc subspace -f two; {HALF}; fake pen in .25 .5; fake pen down .25 .5; fake pen up .25 .5; fake pen out .25 .5; heard b release b; edge b 0', 'b s'),
    ('a key does not stop it', 'one', f'ipc subspace -f two; {HALF}; key 57; edge a -640; {REST}', 'b s'),
    ('the fingers begin in it', 'one', f'ipc subspace -f two; {HALF}; begin; fingers .6 900; edge b -768; edge c 512; fake swipe end 1200', 'c s'),
    ('a sticky window stays', 'one', f'node b -w one -g sticky=on; ipc subspace -f three; {HALF}; shows 640 340 808080; {REST}; node b -g sticky=off; node b -w two', 'c s'),
    ('its popup goes along', 'two', 'b: popup menu b 150 100 100 60; heard b mapped menu; shows 760 400 808080; ipc subspace -f three; '
     f'{HALF}; shows 120 400 808080; shows 760 400 000000; {REST}; b: close menu', 'c s'),
    ('the window that leaves closes', 'one', f'ipc subspace -f two; {HALF}; a: close a; heard a closed a; {REST}; a: open a; node a -w one', 'b s'),
    ('a window opens', 'one', f'ipc subspace -f two; {HALF}; f: open f fixed; shows 500 340 808080; shows 800 340 000000; {REST}; f: close f; heard f closed f', 'b s'),
    ('its monitor goes away', 'one side', f'ipc subspace -f both; {HALF}; monitors SIGHUP 1; edge d 0; monitors SIGUSR2 2; {REST}', 'd e'),
    ('a lock', 'one', f'ipc subspace -f two; {HALF}; hand: lock; heard hand locked; hand: unlock; edge b 0', 'b s'),
    ('the overview', 'one', f'ipc subspace -f two; {HALF}; ipc overview open; ipc overview close; edge b 0', 'b s'),
    ('off', 'one', 'ipc config animation.workspace_change none; ipc config animation.profile none; ipc subspace -f two; edge b 0', 'b s'),
    ('without an animation', 'one', 'ipc config animation.profile none; ipc subspace -f two; edge b 0', 'b s'),
    ('a fade', 'one', f'ipc config animation.workspace_change fade; ipc subspace -f two; fake clock 50000; tint 100 40; tint 640 60; '
     f'ipc subspace -f one; tint 100 40; fake clock 50000; tint 100 60; {REST}; edge a 0', 'a s'),
]]

TURN, SCALE, TILT = 'ipc monitor HEADLESS-1 --transform', 'ipc monitor HEADLESS-1 --scale', 'ipc config -m HEADLESS-1 tilt'
EDGES = '; '.join(f'ipc config -m HEADLESS-1 underscan.{side} %s' for side in ('left', 'right', 'top', 'bottom'))
CHANGE += [[
    ('as it is', 'one', f'alike two; {REST}', 'b s'),
    ('both monitors', 'shore three', f'alike both; {REST}', 'd e'),
    ('one workspace over both', 'shore three', f'ipc config -w both layout.span true; alike both; {REST}; ipc config -w both layout.span false', 'd e'),
    ('turned', 'one', f'{TURN} 90; alike two; {REST}; {TURN} normal', 'b s'),
    ('larger', 'one', f'{SCALE} 1.25; alike two; {REST}; {SCALE} 1', 'b s'),
    ('tilted', 'one', f'{TILT} 3; alike two; {REST}; {TILT} 0', 'b s'),
    ('with underscan', 'one', f'{EDGES % ((40,) * 4)}; alike two; {REST}; {EDGES % ((0,) * 4)}', 'b s'),
    ('fullscreen', 'one', f'node a -t fullscreen; alike two; {REST}; node a -t tiled', 'b s'),
    ('a row of columns', 'one', f'ipc config layout.default columns; f: open f; f: open g; still; alike two; {REST}; f: close f; f: close g; ipc config layout.default tree', 'b s'),
    ('a canvas', 'one', f'ipc config layout.default canvas; f: open f; node a -f; ipc subspace -f two; {HALF}; edge a -640; shows 900 340 000000; edge b 640; '
     f'{REST}; f: close f; heard f closed f; ipc config layout.default tree', 'b s'),
    ('a window over two monitors is only on its own', 'one', 'f: open f fixed; settle; node f -v 600 0; shows 1300 340 808080; alike two; '
     f'shows 600 340 808080; shows 1300 340 000000; {REST}; shows 1300 340 000000; ipc subspace -f one; {HALF}; shows 1300 340 000000; '
     f'{REST}; shows 1300 340 808080; f: close f; heard f closed f', 'a s'),
    ('a private window that leaves', 'one', f'ipc rule -a a private=black; alike two; shows 100 340 000000; shows 1240 340 808080; {REST}; ipc rule -r all', 'b s'),
    ('a private window that comes', 'one', f'ipc rule -a b private=black; alike two; shows 100 340 808080; shows 1240 340 000000; {REST}; ipc rule -r all', 'b s'),
]]

class Follow(Stage):
    """The fingers are at a progress: 1 is the width of the monitor."""
    change = 'none'

    def at_workspaces(self, *names):
        self.both = len(names) > 1
        self.ipc('config', 'animation.workspace_change', 'none')
        if self.change != 'none':
            self.ipc('config', 'animation.profile', 'none')
        for name in ('side', *names):
            self.ipc('subspace', '-f', name)
        if names[-1] == 'both':
            self.node('d', '-f')
        self.move(1900, 20)  # beside each window
        self.rest()
        self.still()
        self.places = {name: w['box'] for name, w in self.windows().items()}
        if self.change != 'none':
            self.ipc('config', 'animation.profile', 'slow')
            self.ipc('config', 'animation.workspace_change', self.change)
        self.stream.catch_up()
        self.stream.sent = []
        self.revision = self.stream.revision

    def begin(self):
        self.progress = 0
        self.fake('swipe', 'begin', 3)

    def fingers(self, progress, ms):
        by, self.progress = float(progress) - self.progress, float(progress)
        self.fake('swipe', 'update', round(-1280 * by), 0, ms)

    def still(self):
        """The frames of the monitors, once they stand still."""
        before, end = None, time.monotonic() + HANG
        while before != (before := self.query('--perf')['frames']):
            assert time.monotonic() < end, f'a monitor draws for {HANG} s'
            time.sleep(.1)
        return before

    def changes(self):
        """How often the stream has changed in this row."""
        self.settle()
        self.stream.catch_up()
        return self.stream.revision - self.revision

    def edge(self, name, by):
        """The window is so far to the right of its place, with black beside it."""
        self.still()
        box = self.places[name]
        second = box['x'] >= 1280
        left, right = box['x'] % 1280 + int(by), box['x'] % 1280 + box['width'] + int(by)
        want = {x: color for x, color in ((left - 9, BLACK), (left + 1, GREY), (right - 9, GREY), (right + 1, BLACK)) if 0 <= x <= 1272}
        got = {x: self.look(f'HEADLESS-{1 + second}', x, 340, 8, 8) for x in want}
        assert got == want, f'{name} at {by}: {got}, not {want}'
        if self.both:  # the other monitor moves too
            return
        beyond = ('HEADLESS-1', 760, 0, 520, 720) if second else ('HEADLESS-2', 0, 0, 520, 720)
        got = self.look(*beyond)
        assert got == BLACK, f'{name} at {by} is over the edge of its monitor: {got}'

    def shows(self, x, y, color):
        self.still()
        x = int(x)
        got = self.look(f'HEADLESS-{1 + x // 1280}', x % 1280, y, 8, 8)
        assert got == color, f'{got} at {x} {y}, not {color}'

    def tint(self, x, grey):
        """In a fade, which draws all the time."""
        want = int(grey, 16)
        self.until(lambda: abs(int(self.look('HEADLESS-1', int(x), 340, 8, 8)[:2], 16) - want) <= 2, f'{grey} at {x}')

    def picture(self, progress, leaves, comes):
        by = round(-1280 * float(progress))
        self.edge(leaves, by)
        self.edge(comes, by + (1280 if by < 0 else -1280))
        frames = self.still()
        time.sleep(.3)
        assert self.still() == frames, 'a frame while the fingers rest'
        assert self.changes() == 0, f'the stream changes in the swipe: {self.stream.sent}'

    def alike(self, workspace):
        """Half of the way by a command has the picture of half of the way with the fingers."""
        def pictures():
            self.still()
            return [self.capture(f'HEADLESS-{monitor}') for monitor in (1, 2)]
        before = pictures()
        width = next(m['box']['width'] for m in self.state().monitors.values() if m['connector'] == 'HEADLESS-1')
        self.begin()
        self.fingers(width / 1280 / 2, 900)
        want = pictures()
        self.fake('swipe', 'end', 1200)
        self.wait(lambda: pictures() == before, 'the way back')
        self.ipc('subspace', '-f', workspace)
        self.fake('clock', 50000)
        got = pictures()
        assert before != want
        for one, other in zip(got, want):
            assert one == other, f'other than the fingers: {changed(one, other)}'

    def asleep(self):
        """New content of a hidden window gets no answer, and no monitor draws for it."""
        hidden = [name for name, w in self.windows().items() if not w['visible']]
        frames = self.still()
        self.forget()
        for name in hidden:
            self.named[name]('draw', name)
        time.sleep(.3)
        self.settle()
        assert not self.news(), f'a hidden window draws: {self.news()}'
        assert self.still() == frames, f'a monitor draws for one of {hidden}'


def follow(rows, change='none'):
    config = 'animation("slow", {show = {duration_ms = 100000000, curve = "linear"}, hide = {duration_ms = 0}})\n' if change != 'none' else ''
    config += f'config{{["gestures.follow_fingers"] = true, ["animation.profile"] = "{"default" if change == "none" else "none"}"}}\n' + ''.join(
        f'workspace("{name}", {{"HEADLESS-{monitor}"}})\n' for name, monitor in
        (('one', 1), ('two', 1), ('three', 1), ('side', 2), ('shore', 2)))
    config += 'workspace("both", {"HEADLESS-1"}, {"HEADLESS-2"})\nworkspace("new", {"any"})\n'
    with Follow(config) as stage:
        stage.change = change
        stage.named['hand'] = stage.hand
        for name, workspace in (('s', 'side'), ('t', 'shore'), ('a', 'one'), ('b', 'two'), ('c', 'three')):
            stage.ipc('subspace', '-f', workspace)
            stage.open(name, 'pointer', 'gestures', fixed=name != 'a')
        for name, monitor in (('d', 1), ('e', 2)):
            stage.do(f'ipc subspace -f both; ipc monitor -f HEADLESS-{monitor}')
            stage.open(name, 'pointer', fixed=True)
        stage.start('f')
        wrong = []
        for what, workspaces, steps, shown in share(rows):
            stage.at_workspaces(*workspaces.split())
            try:
                stage.do(('begin; ' if 'fingers' in steps else '') + steps)
                time.sleep(.3)  # the end of a swipe has no event, and no frame when nothing moves on the monitor
                stage.still()
                got = sorted((not w['focused'], name) for name, w in stage.windows().items() if w['visible'])
                assert ' '.join(name for _, name in got) == shown, f'{got} at the end'
                if set(steps.replace(';', '').split()) & {'ipc', 'alike', 'node', 'hand:', 'monitors', 'open', 'close', 'plug'} == set():
                    goes = shown[0] != {'one': 'a', 'two': 'b', 'three': 'c', 'side': 's', 'shore': 't', 'both': 'd', 'new': 'f'}[workspaces.split()[-1]]
                    assert stage.changes() == goes * steps.count('fake swipe end') or 'cancel' in steps, f'{stage.changes()} changes: {stage.stream.sent}'
                stage.asleep()
                if shown[0] in 'abc' and not stage.changes() and shown[0] in stage.places:
                    stage.edge(shown[0], 0)
            except AssertionError as error:
                wrong.append(f'{what}: {error}')
        assert not wrong, '\n'.join(wrong)


# --- snap: a floating window that is let go at an edge of the monitor fills that half. With these gaps a client that draws in
# steps of 8 fills it. `a` opens at 320 144 640 432, and `grab` takes it at a quarter of its box, so at 160 108 of this one.
WEST, EAST, NORTH, SOUTH, BESIDE = '8 8 624 704', '648 8 624 704', '8 8 1264 344', '8 368 1264 344', '1288 8 624 704'
SNAPPED = f'grab; move 3 300; drop; box a {WEST}'
SNAPS = [
    *[(f'the {side} edge, and away again', f'grab; move {at}; preview {half}; drop; preview; box a {half}; grab; move 700 400; preview; drop; box a 540 292 640 432')
      for side, at, half in (('left', '3 300', WEST), ('right', '1277 300', EAST), ('upper', '600 3', NORTH), ('lower', '600 717', SOUTH))],
    ('off by default', 'ipc config floating.snap false; grab; move 3 300; preview; drop; box a -157 192 640 432'),
    ('not beside the edge', 'grab; move 9 300; preview; drop; box a -151 192 640 432'),
    ('not on the way over it', 'grab; move 3 300; move 600 300; preview; drop; box a 440 192 640 432'),
    ('in a corner the nearer edge', f'grab; move 2 5; drop; box a {WEST}; grab; move 5 2; drop; box a {NORTH}'),
    ('Escape leaves it where it is', 'grab; move 3 300; key 1; preview; drop; box a -157 192 640 432'),
    ('the edge between two monitors, from the left', f'grab; move 1277 300; preview {EAST}; drop; box a {EAST}; on a one; grab; move 700 400; drop; box a 540 292 640 432'),
    ('and from the right', f'grab; move 1283 300; preview {BESIDE}; move 1600 300; preview; move 1283 300; drop; box a {BESIDE}; on a side'),
    ('it lies above the tiles, which stay', f'b: open b; box b 8 8 1264 704; {SNAPPED}; box b 8 8 1264 704'),
    ('below a bar, also one that comes later', 'b: layer bar top 32; grab; move 600 3; preview 8 40 1264 328; drop; box a 8 40 1264 328; b: close bar; box a 8 8 1264 344'),
    ('a resize goes on from the half', f'{SNAPPED}; node a -z right 104 0; box a 8 8 728 704; node a -v 8 0; box a 16 8 728 704'),
    ('also with the pointer', f'{SNAPPED}; hand: modifiers 64; move 620 300; press 273; move 724 300; release 273; hand: modifiers 0; box a 8 8 728 704'),
    *[(f'node -t {state} ends it, and all of its own box is on the monitor', f'{SNAPPED}; {steps}; box a 0 192 640 432')
      for state, steps in (('floating', 'node a -t floating'), ('tiled', 'node a -t tiled; box a 8 8 1264 704; node a -t floating'),
                           ('maximized', 'node a -t maximized; box a 8 8 1264 704; node a -t maximized'))],
    ('below fullscreen', f'{SNAPPED}; node a -t fullscreen; box a 0 0 1280 720; node a -t fullscreen; box a {WEST}'),
    ('minimized, and shown again', f'{SNAPPED}; node a -g minimized=on; node a -f; box a {WEST}'),
    ('to the other monitor by command', f'{SNAPPED}; node a -m HEADLESS-2; box a {BESIDE}; node a -m HEADLESS-1; box a {WEST}'),
    ('below a fullscreen window of the other monitor, which then has the focus', 'ipc monitor HEADLESS-2 -f; b: open b; node b -t fullscreen; node a -f; grab; '
     'move 1900 300; on a side; is_ b focused True; drop; is_ b focused True; node a -v 0 1'),
    ('over it and back: it has the focus again', 'ipc monitor HEADLESS-2 -f; b: open b; node b -t fullscreen; node a -f; grab; '
     'move 1900 300; on a side; is_ b focused True; move 300 300; on a one; is_ a focused True; drop; is_ a focused True'),
    ('its monitor goes and comes back', f'grab; move 1283 300; drop; box a {BESIDE}; monitors SIGHUP 1; monitors SIGUSR2 2; box a {BESIDE}'),
    ('its monitor goes before the button is up', 'to a 600 108; hand: modifiers 64; press; move 1283 300; monitors SIGHUP 1; drop; on a one; is_ a visible True'),
    ('a click at the edge is no drag', 'node a -v -320 -144; box a 0 0 640 432; to a 4 100; hand: modifiers 64; press; drop; box a 0 0 640 432'),
    ('other gaps', f'{SNAPPED}; ipc config outer_gap 16; box a 16 16 616 688; ipc config outer_gap 8; box a {WEST}'),
    ('its client chooses another size', f'{SNAPPED}; a: size a 400 304; box a 120 208 400 304'),
    ('its client moves it', f'to a 160 108; press; a: move a; move 3 300; preview {WEST}; release; box a {WEST}'),
    ('one that has one size stands in the middle', 'b: open b fixed; node a -k; middle b; grab b; move 3 300; drop; middle b 8 8 624 704; grab b; move 700 400; drop; size b'),
    ('X11', f'x11 b; node b -t floating; grab b; move 3 300; drop; box b {WEST}; grab b; move 700 400; drop; box b 540 292 640 432'),
    ('X11: another border', f'x11 b; node b -t floating; grab b; move 3 300; drop; ipc config border_width 8; settle; box b {WEST}; grab b; move 700 400; drop; box b 540 292 640 432'),
    ('X11: its client chooses no other place', f'x11 b; node b -t floating; grab b; move 3 300; drop; box b {WEST}; b: box b 100 100 304 304; settle; box b {WEST}'),
] + ([('a finger', f'finger down 7 a 160 108; a: move a; fake touch motion 7 0.002 0.4; preview {WEST}; finger up 7; box a {WEST}')] if FAKES else [])


class Snap(Stage):
    def grab(self, name='a'):
        box = self.windows()[name]['box']
        self.to(name, box['width'] // 4, box['height'] // 4)
        self.hand('modifiers', '64')
        self.press()

    def drop(self):
        self.release()
        self.hand('modifiers', '0')

    def preview(self, *box):
        """It reaches into each corner of this box and no further. Without a box it is in none of the halves."""
        def colored(x, y):
            return self.look(f'HEADLESS-{1 + x // 1280}', x % 1280, y, 4, 4) == '5cc4c4'

        def corners(box, by):
            x, y, width, height = map(int, box)
            return [colored(left, top) for left in (x - by, x + width - 4 + by) for top in (y - by, y + height - 4 + by)]
        if box:
            self.until(lambda: corners(box, 0) == [True] * 4 and corners(box, 4) == [False] * 4, f'the preview at {box}')
        else:
            self.until(lambda: not any(sum((corners(half.split(), 0) for half in (WEST, EAST, NORTH, SOUTH, BESIDE)), [])), 'no preview')

    def size(self, name):
        """As when it opened."""
        self.until(lambda: list(self.windows()[name]['box'].values())[2:] == self.own, lambda: f'{name} to be {self.own}: {self.windows()[name]["box"]}')

    def middle(self, name, *box):
        """In the middle of this box, in its own size. Without a box: this is its own size."""
        if not box:
            self.own = list(self.windows()[name]['box'].values())[2:]
            return
        x, y, width, height = map(int, box)
        self.box(name, x + (width - self.own[0]) // 2, y + (height - self.own[1]) // 2, *self.own)

    def on(self, name, subspace):
        self.until(lambda: self.windows()[name]['subspace']['name'] == subspace, f'{name} on {subspace}')

    def x11(self, name):
        self.x11_display()
        self.open(name, program='X11_TEST_CLIENT_BIN')


def snap():
    wrong = []
    for what, steps in share(SNAPS):
        with Snap('workspace("one", {"HEADLESS-1"}) workspace("side", {"HEADLESS-2"})\nconfig{outer_gap = 8, inner_gap = 16, '
                  '["floating.snap"] = true, ["drop_preview.fill_alpha"] = 1, ["drop_preview.fade_duration_ms"] = 0}') as stage:
            try:
                stage.named['hand'] = stage.hand
                if 'x11 b' not in steps:
                    stage.start('b')
                stage.do(f'open a pointer touch; node a -t floating; box a 320 144 640 432; {steps}')
            except AssertionError as error:
                wrong.append(f'{what}: {error}')
    assert not wrong, '\n'.join(wrong)


TABLES = {'targets': targets, 'moves': moves, 'stays': stays, 'changes': changes, 'holds': holds, 'covers': covers, 'focus': focus,
          'fades': fades, 'slides': slides, 'undrawn': undrawn, 'keyboard': keyboard,
          'dialogs': lambda: dialogs('WAYLAND_CLIENT_BIN', 'child'),
          'dialogs_modal': lambda: dialogs('WAYLAND_CLIENT_BIN', 'modal'),
          'dialogs_x11': lambda: dialogs('X11_TEST_CLIENT_BIN', 'child'), 'touch': touch_and_pen,
          'panels': panels, 'games': games, 'travels': travels, 'drags': drags, 'settings': settings, 'triggers': triggers,
          'gestures': gestures, 'snap': snap} | {f'follow_{i}': lambda rows=rows: follow(rows) for i, rows in enumerate(FOLLOW, 1)} | {
              f'change_{i}': lambda rows=rows: follow(rows, 'slide') for i, rows in enumerate(CHANGE, 1)}
TABLES[sys.argv[1]]()
