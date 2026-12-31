#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A client that changes a few pixels, as the cursor of a terminal does, makes shale draw only these, whatever
shale adds to its window, also on a turned monitor. The monitor shows the change and nothing else moves. At an uneven scale
it shows what a whole redraw does. When its tile has grown, a client that draws its old size again comes to the middle."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session, changed, pixel, share  # noqa: E402
from wire import Wire  # noqa: E402

PLAIN = {'opacity': '1.0', 'corner': '0', 'border': '"off"'}
CASES = {  # the rule of the window beside PLAIN, how the client opens it, settings from here on
    'plain': ({}, [], {}),
    'with a border': ({'border': '"on"'}, [], {}),
    'with corners': ({'corner': '12'}, [], {}),
    'transparent': ({'opacity': '0.9'}, [], {}),
    'with a shadow of the client': ({'opacity': '0.9'}, ['shadow'], {}),
    'with a shadow around a subsurface': ({}, ['gtk'], {}),
    'with a shadow around a subsurface, transparent': ({'opacity': '0.8', 'corner': '12'}, ['gtk'], {}),
    'larger than its tile': ({'opacity': '0.9', 'corner': '12'}, [], {}),
    'smaller than its tile': ({'opacity': '0.9', 'state': '"tiled"'}, ['fixed'], {}),
    'floating': ({'opacity': '0.9', 'corner': '12', 'border': '"on"', 'state': '"floating"'}, [], {}),
    'with blur': ({'opacity': '0.9', 'corner': '12', 'border': '"on"'}, [], {'blur.enabled': 'true'}),
}
# On a turned monitor: one of each way that a change goes to the glass, with a place of its own, cut, and grown by a blur.
TURNED = 'plain', 'with a shadow around a subsurface, transparent', 'larger than its tile', 'with blur'
RULES = ''.join('rule("w%d", {%s})\n' % (i, ', '.join(f'{k} = {v}' for k, v in (PLAIN | rule).items()))
                for i, (rule, _, _) in enumerate(CASES.values()))
RULES += 'rule("f*", {state = "floating"})\nrule("uneven", {opacity = 0.8, corner = 12, border = "on"})\n'


with Session(RULES) as session:
    client = session.client()

    def drawn():
        """The pixels that the monitor drew, once it stands still."""
        before = None
        while before != (before := session.query('--perf')['damage_px']):
            time.sleep(.1)
        return before

    def change(verb, window):
        client(verb, window)
        session.wait(lambda: client.take(f'frame {window}'), f'the frame of {verb}')
        return drawn()

    wrong = []
    def check_cases(turn, cases):
        session.ipc('monitor', 'HEADLESS-1', '--transform', turn)
        for i, (case, (_, how, settings)) in enumerate(CASES.items()):
            if case not in cases:
                continue
            window = f'w{i}'
            for key, value in settings.items():
                session.ipc('config', key, value)
            client('open', window, *how)
            if 'larger' in case:
                client('size', window, '1288', '728')
            drawn()
            pixels = change('draw', window)
            pictures = [session.capture()]
            for _ in range(2):  # on and off again
                pixels = drawn()
                pixels = change('blink', window) - pixels
                print(f'{turn}, {case}: {pixels} pixels', flush=True)
                if pixels > 10*18:  # a scaled edge reaches one pixel further
                    wrong.append(f'{turn}, {case}: shale draws {pixels} pixels for a change of 8x16')
                pictures.append(session.capture())
            boxes = changed(pictures[0], pictures[1]), changed(pictures[0], pictures[2])
            if 'blur' not in case and boxes[0][2:] != (8, 16) or boxes[1][2:] != (0, 0):
                wrong.append(f'{turn}, {case}: the cursor changes {boxes[0][2:]} pixels of the monitor, and {boxes[1][2:]} stay')
            if 'shadow' in case and boxes[0][:2] != (40, 40):  # the window fills the monitor
                wrong.append(f'{turn}, {case}: the cursor is at {boxes[0][:2]}, not 40, 40')
            client('close', window)

    def check_uneven():
        """The buffer has a shadow, which shale cuts off, and its border puts it off the whole pixels."""
        session.ipc('config', 'animation.profile', 'none')
        for scale in '1.25', '1.75':
            session.ipc('monitor', 'HEADLESS-1', '--scale', scale)
            client('open', 'uneven', 'shadow')
            change('draw', 'uneven')
            for _ in range(2):  # on and off again
                change('blink', 'uneven')
                small = session.capture()
                for turn in '180', 'normal':  # the monitor draws all of it
                    session.ipc('monitor', 'HEADLESS-1', '--transform', turn)
                    drawn()
                whole = session.capture()
                most = max(abs(a - b) for a, b in zip(small[2], whole[2]))
                if most > 1:  # llvmpipe rounds a pixel by the box it draws
                    wrong.append(f'scale {scale}: a small redraw and a whole one differ in {changed(small, whole)}, by up to {most}')
            client('close', 'uneven')

    def check_others():
        # Its card in the Overview draws no more than that either.
        client('open', 'w0')
        session.ipc('overview', 'open')
        drawn()
        for _ in range(2):
            before = drawn()
            pixels = change('blink', 'w0') - before
            print(f'in the Overview: {pixels} pixels', flush=True)
            if pixels > 10*18:
                wrong.append(f'in the Overview shale draws {pixels} pixels for a change of 8x16')
        session.ipc('overview', 'close')
        client('close', 'w0')

        client('open', 'w0')
        client('open', 'w1')
        session.ipc('node', '-f', next(w['id'] for w in session.state().listed() if w['app_id'] == 'w0'))
        drawn()
        client('freeze', 'w0')
        client('close', 'w1')
        time.sleep(.3)  # its new tile waits 150 ms for it
        change('draw', 'w0')
        width, height, pixels = session.capture()
        inside = [i for i in range(0, len(pixels), 3) if pixels[i:i + 3] == b'\x80\x80\x80']
        left, right = min(i//3 % width for i in inside), max(i//3 % width for i in inside)
        if right - left + 1 > width*3//4 or abs(left - (width - 1 - right)) > 1:
            wrong.append(f'a window in a tile that grew is from {left} to {right} on a monitor of {width}')
        client('close', 'w0')
        # Each window has its own count, so that a drawing one can be found.
        for window in 'xy':
            client('open', window)
        drawn()
        count = {key: w['commits'] for key, w in session.query('--perf')['windows'].items()}
        client('draw', 'y')
        now = {key: w['commits'] for key, w in session.query('--perf')['windows'].items()}
        x, y = (str(w['id']) for name in 'xy' for w in session.state().listed() if w['app_id'] == name)
        if (now[x] - count[x], now[y] - count[y]) != (0, 1):
            wrong.append(f'one commit of y: {count}, then {now}')
        # NVIDIA frees its copies of the pixels only when the context goes back: once in 16 MB, which is 5 of these windows.
        for window in 'xy':
            client('close', window)
        client('open', 'w0')
        for verb, least, most in (('draw', 2, 3), ('blink', 0, 0)):
            before = session.query('--perf')['context_returns']
            for _ in range(10):
                change(verb, 'w0')
            returns = session.query('--perf')['context_returns'] - before
            if not least <= returns <= most:
                wrong.append(f'10 x {verb}: the context went back {returns} times, not {least} to {most}')
        # The order of the windows is new at each command, and what nobody moved is not drawn again
        for what, command in (('no empty cell', None), ('a preselection', '-p east'), ('an empty cell', '-i')):
            if command:
                session.ipc('node', *command.split())
            before = drawn()
            session.ipc('node', '-f', session.state().listed()[0]['id'])
            if pixels := drawn() - before:
                wrong.append(f'{what}: the focus for the window that has it draws {pixels} pixels')
        # A window that hides stays between the others, and nobody sees it.
        for window in 'f1', 'f2', 'f3':
            client('open', window)
        ids = {w['app_id']: w['id'] for w in session.state().listed()}
        session.ipc('node', ids['f2'], '-g', 'minimized=on')
        before = drawn()
        session.ipc('node', ids['f3'], '-f')
        if pixels := drawn() - before:
            wrong.append(f'below it a window hides: the focus for the window that has it draws {pixels} pixels')
        for window in 'f1', 'f2', 'f3', 'w0':
            client('close', window)
        # A subsurface goes below its parent, which is one too. The window cuts the left half of the parent, so shale has it at another place
        # than wlroots.
        wire = Wire(session)
        for step in ('window v 1320 760', 'v.xdg.set_window_geometry 20 20 1280 720', 'v.commit', 'bind c wl_subcompositor',
                     'surface red', 'c.get_subsurface u red v', 'u.set_position -80 120', 'u.set_desync', 'buffer r 200 200 ffff0000', 'red.attach r 0 0',
                     'surface green', 'c.get_subsurface w green red', 'w.set_position 110 0', 'buffer g 100 100 ff00ff00', 'green.attach g 0 0',
                     'compositor.create_region all', 'all.add 0 0 100 100', 'green.set_opaque_region all', 'green.commit',
                     'red.commit', 'v.commit', 'red.commit'):  # at the last one shale has its form from the one before
            wire(*step.split())
        drawn()
        pictures = [pixel(session.capture(), 60, 150)]
        wire('w.place_below', 'red')
        wire('red.commit')
        drawn()
        pictures.append(pixel(session.capture(), 60, 150))
        if pictures != [(0, 255, 0), (255, 0, 0)]:
            wrong.append(f'a subsurface goes below its parent: the monitor shows {pictures}')
        wire.close()

    for check in share([lambda: check_cases('normal', CASES), lambda: check_cases('flipped-270', TURNED), check_others, check_uneven]):
        check()
    client.kill()
    assert not wrong, '\n'.join(wrong)
