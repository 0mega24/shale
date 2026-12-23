#!/usr/bin/env python3
"""Wire-level desktop protocol tests against a real isolated compositor."""
from collections import Counter
import json
import os
import re
import signal
from pathlib import Path
import subprocess
import sys
import tempfile
import time
from desktop_session import capture, headless_env, pixel, start_shale, wait_until, write_config, write_cursor_theme

case = sys.argv[1] if len(sys.argv) > 1 else 'all'


def drm_render_node_usable():
    """wl_drm needs a hardware renderer with a DRM FD: not the forced software one."""
    if os.environ.get('WLR_RENDERER_FORCE_SOFTWARE', '0') not in ('', '0'):
        return False, 'WLR_RENDERER_FORCE_SOFTWARE is set'
    import glob
    nodes = glob.glob('/dev/dri/renderD*')
    if not any(os.access(n, os.R_OK | os.W_OK) for n in nodes):
        return False, 'no usable /dev/dri/renderD* node'
    return True, ''


if case == 'legacy-drm':
    usable, why = drm_render_node_usable()
    if not usable:
        print('SKIP: no usable DRM render node')
        print('legacy-drm skipped: %s' % why, file=sys.stderr)
        sys.exit(77)
# The state that a window gets which asks for maximize before it opens (shale-qxry).
initial_maximized = {'initial-maximized': 'tiled', 'initial-maximized-floating': 'floating'}
processes = []
streams = []
with tempfile.TemporaryDirectory(prefix='shale-protocols-') as runtime:
    env = headless_env(runtime, WLR_HEADLESS_OUTPUTS='2')

    def start(binary, label, extra=None):
        path = Path(runtime) / (label + '.log')
        stream = path.open('w')
        streams.append(stream)
        proc = subprocess.Popen([env[binary]], env=env | (extra or {}), stdin=subprocess.PIPE,
                                stdout=stream, stderr=subprocess.STDOUT, text=True)
        processes.append(proc)
        return proc, path

    def wait_for(proc, log, marker, timeout=8):
        def seen():
            exited = proc.poll() is not None  # before the read: its last lines count
            if marker in log.read_text():
                return True
            assert not exited, (proc.returncode, log.read_text()[-4000:])
        wait_until(seen, timeout, lambda: (marker, log.read_text()[-5000:]))

    def ipc(*args):
        result = subprocess.run([env['SHALEC_BIN'], *args], env=env,
                                text=True, capture_output=True, timeout=5)
        assert result.returncode == 0, (args, result.stdout, result.stderr)
        return result.stdout

    def command(text):
        before = client_log.read_text().count('done ' + text + '\n')
        client.stdin.write(text + '\n')
        client.stdin.flush()
        def done():
            if client_log.read_text().count('done ' + text + '\n') > before:
                return True
            assert client.poll() is None, client_log.read_text()[-4000:]
        wait_until(done, 5, lambda: client_log.read_text()[-4000:])

    if case == 'urgency':
        write_config(env, 'bind("a", "' + runtime + '/focus-target.sh")\n')

    if case == 'layer-moved':
        # Long enough that the push lands inside the open animation, short enough to end in the case.
        write_config(env, 'profile("slow-open", {open = {duration_ms = 1000, tracks = {"scale"},'
                          ' scale_from = 0.5, curve = "linear"}})\n')

    if case == 'layer-animated':
        # Long enough that every click lands inside the open animation (shale-g5c).
        write_config(env, 'profile("slow-open", {open = {duration_ms = 60000, tracks = {"scale"},'
                          ' scale_from = 0.5, curve = "linear"}})\n')

    if case == 'transient-seat':
        # The open animation stretches the 100x100 buffer over the tile; when it ends early in the
        # pointer scan, the click hit-test misses the entered point (shale-7pl).
        write_config(env, 'config("animation.profile", "none")\n')

    if case == 'transient-cursor':
        env['XCURSOR_PATH'] = runtime + '/icons'
        write_cursor_theme(Path(runtime) / 'icons/squares/cursors', (24, 48))
        write_config(env, 'config("animation.profile", "none")\nconfig("cursor.theme", "squares")\n')

    if case == 'transient-animated':
        # The pointer enters during the open animation and clicks after it ends (shale-cb2).
        write_config(env, 'profile("slow-open", {open = {duration_ms = 1500, tracks = {"scale"},'
                          ' scale_from = 0.5, curve = "linear"}})\n'
                          'config("animation.profile", "slow-open")\n')

    if case == 'initial-maximized-floating':
        write_config(env, 'rule("desktop-protocol-test:*:*", {state = "floating"})\n')

    if case == 'content-crop':
        write_config(env, 'config("border_width", 0)\n'
                          'config("corner.radius", 0)\n'
                          'config("opacity.enabled", false)\n'
                          'config("blur.enabled", false)\n')

    try:
        log = Path(runtime) / 'compositor.log'
        compositor = start_shale(env, log)
        processes.append(compositor)
        ipc('monitor', '-f', 'HEADLESS-1')
        client, client_log = start('DESKTOP_PROTOCOL_CLIENT_BIN', 'client', {'SHALE_INITIAL_FULLSCREEN': '1'} if case == 'initial-fullscreen' else {'SHALE_INITIAL_MAXIMIZED': '1'} if case in initial_maximized else {'SHALE_NONMODAL_DIALOG': '1'} if case == 'dialog-default' else {'SHALE_TRANSIENT_CLICK_DELAY_MS': '2500'} if case == 'transient-animated' else None)
        wait_for(client, client_log, 'ready')
        assert case in {'all', 'pointer-constraint', 'underscan', 'content-crop', 'workspace-focus', 'shell-map', 'clipboard', 'primary', 'foreign',
                        'xdg-shell', 'power', 'idle', 'bell', 'registry',
                        'dmabuf', 'content-type', 'output-scale', 'virtual-pointer', 'virtual-keyboard', 'shortcuts', 'dialog', 'icon', 'legacy-drm', 'export-dmabuf', 'color-management', 'text-input', 'input-method', 'tearing', 'workspace', 'pacing', 'drag-drop', 'drag-invalid', 'toplevel-drag', 'transient-seat', 'transient-animated', 'transient-cursor', 'activation', 'window-state', 'popup', 'menu-grab', 'under-fullscreen', 'fullscreen-output', 'initial-fullscreen', *initial_maximized, 'layer-focus', 'layer-animated', 'foreign-controls', 'cursor-shape', 'subsurface', 'viewport', 'fractional-scale', 'single-pixel', 'alpha', 'presentation', 'decoration', 'kde-decoration', 'wlr-clipboard', 'gamma', 'foreign-parent', 'foreign-idle', 'dialog-default', 'urgency', 'layer-moved', 'parked-focus'}, case
        if case == 'underscan':
            command('keyboard-keepalive')
            def window():
                return next(w for w in json.loads(ipc('query', '--windows'))
                            if w['app_id'] == 'desktop-protocol-test')

            def monitor():
                return next(m for m in json.loads(ipc('query', '-M', '--json'))
                            if m['connector'] == 'HEADLESS-1')

            physical = monitor()['rectangle']
            identity = ':'.join(monitor()['identity'][key] for key in ['make', 'model', 'serial'])
            config = write_config(env, f'config_for({json.dumps(identity)}, "underscan.top", 17)\n')
            compositor.send_signal(signal.SIGUSR1)
            wait_until(lambda: monitor()['content_rectangle']['y'] == physical['y'] + 17, 3,
                       lambda: log.read_text()[-4000:])
            assert window()['rectangle']['y'] == physical['y'] + 17, window()
            config.write_text('')
            compositor.send_signal(signal.SIGUSR1)
            wait_until(lambda: monitor()['content_rectangle'] == physical, 3,
                       lambda: log.read_text()[-4000:])
            for edge, value in [('top', 30), ('right', 45), ('bottom', 50), ('left', 40)]:
                ipc('config', '-m', 'HEADLESS-1', 'underscan.' + edge, str(value))
            safe = dict(x=physical['x'] + 40, y=physical['y'] + 30,
                        width=physical['width'] - 85, height=physical['height'] - 80)
            assert monitor()['content_rectangle'] == safe, monitor()
            other = next(m for m in json.loads(ipc('query', '-M', '--json'))
                         if m['connector'] != 'HEADLESS-1')
            assert other['content_rectangle'] == other['rectangle'], other
            assert window()['rectangle'] == safe, window()
            command('layer-picker')
            assert f"layer-size={safe['width']},40" in client_log.read_text()
            tiled = window()['rectangle']
            assert tiled['y'] == safe['y'] + 40 and tiled['height'] == safe['height'] - 40, tiled
            command('layer-none')
            ipc('node', window()['id'], '-t', 'fullscreen')
            assert window()['rectangle'] == safe, window()
            ipc('config', '-m', 'HEADLESS-1', 'underscan.left', '60')
            safe['x'] += 20
            safe['width'] -= 20
            assert window()['rectangle'] == safe, window()
            for edge in ['top', 'right', 'bottom', 'left']:
                ipc('config', '-m', 'HEADLESS-1', 'underscan.' + edge, '0')
            assert window()['rectangle'] == physical, window()
            command('unfullscreen')
            command('keyboard-release')
            # Not an int, or negative: the config schema refuses the write (shale-bf9.7, shale-iie).
            for value in ['-5', 'junk', '2147483648']:
                bad = subprocess.run([env['SHALEC_BIN'], 'config', '-m', 'HEADLESS-1',
                                      'underscan.left', value], env=env, text=True,
                                     capture_output=True, timeout=5)
                assert bad.returncode != 0, (value, bad.stdout)
                assert monitor()['content_rectangle'] == physical, monitor()
            ipc('config', '-m', 'HEADLESS-1', 'underscan.left', '2147483647')
            ipc('config', '-m', 'HEADLESS-1', 'underscan.right', '2147483647')
            assert monitor()['content_rectangle']['width'] == 1, monitor()
        if case == 'content-crop':
            command('geometry-pattern')
            for state in ('tiled', 'floating', 'tiled'):
                ipc('node', '-t', state)
                # Settled: the window has the new state, and the box and the whole frame
                # (no fade or move running) are the same in two captures.
                boxes, frames = [], []
                def settled():
                    w = next(w for w in json.loads(ipc('query', '--windows'))
                             if w['app_id'] == 'desktop-protocol-test')
                    boxes.append(w['rectangle'])
                    frames.append(capture(env))
                    return (w['state'] == state and len(boxes) > 1 and boxes[-1] == boxes[-2]
                            and frames[-1] == frames[-2])
                wait_until(settled, 5, lambda: (state, boxes[-2:]))
                for redraw in range(5):
                    command('geometry-redraw')
                    window = next(w for w in json.loads(ipc('query', '--windows'))
                                  if w['app_id'] == 'desktop-protocol-test')
                    box = window['rectangle']
                    frame = capture(env)
                    # The 320x200 geometry is drawn at native size, centered when the
                    # box is larger, never stretched (shale-pnd).
                    content = {'x': box['x'] + max(0, (box['width'] - 320) // 2),
                               'y': box['y'] + max(0, (box['height'] - 200) // 2),
                               'width': min(320, box['width']), 'height': min(200, box['height'])}
                    for fraction, expected in ((.1, (255, 0, 0)),
                                               (.9, (0, 0, 255))):
                        point = (content['x'] + int(content['width'] * fraction),
                                 content['y'] + content['height'] // 2)
                        assert pixel(frame, *point) == expected, (state, redraw, box, point, pixel(frame, *point))
                    if box['width'] > 330:
                        point = (box['x'] + 2, box['y'] + box['height'] // 2)
                        assert pixel(frame, *point) not in {(255, 0, 0), (0, 0, 255), (0, 255, 0)}, \
                            (state, redraw, box, point, pixel(frame, *point))
            # A popup anchored at the geometry origin follows the centered content.
            command('geometry-popup')
            point = (content['x'] + 10, content['y'] + 10)

            def popup_drawn():
                global frame
                frame = capture(env)
                return pixel(frame, *point) not in {(255, 0, 0), (0, 0, 255), (0, 255, 0)}
            wait_until(popup_drawn, 5, lambda: ('popup', box, point, pixel(frame, *point)))
        if case == 'pointer-constraint':
            window = next(w for w in json.loads(ipc('query', '--windows'))
                          if w['app_id'] == 'desktop-protocol-test')
            origin = window['monitor']['name'] + '/' + window['desktop']['name']
            ipc('node', '-f', window['id'])
            ipc('monitor', '-a', 'pointer-away')

            def released():
                command('pointer-status')
                return client_log.read_text().rsplit('constraint active=', 1)[1].startswith('0')
            # A tiled target on the hidden desktop for the reinsert case.
            ipc('desktop', '-f', 'pointer-away')
            other, other_log = start('DESKTOP_PROTOCOL_CLIENT_BIN', 'other')
            wait_for(other, other_log, 'ready')
            other_id = next(w['id'] for w in json.loads(ipc('query', '--windows'))
                            if w['id'] != window['id'])
            # Hiding the window that holds a lock or confine releases it
            # without pointer motion.
            for constraint, hide, restore in (
                    ('lock', ('node', window['id'], '-g', 'hidden=on'),
                     ('node', window['id'], '-g', 'hidden=off')),
                    ('lock', ('node', window['id'], '-n', other_id),
                     ('node', window['id'], '-d', origin)),
                    ('lock', ('node', window['id'], '-d', 'pointer-away'), None)):
                ipc('desktop', '-f', origin)
                # The hide fade of the other window ends in a rebase; let it end first.
                wait_until(lambda: not any(w['visible'] for w in json.loads(ipc('query', '--windows'))
                                           if w['id'] == other_id), 5, 'other window hidden')
                ipc('node', '-f', window['id'])
                command('pointer-' + constraint)
                ipc(*hide)
                wait_until(released, 5, lambda: (hide, client_log.read_text()[-4000:]))
                command('pointer-release')
                if restore:
                    ipc(*restore)
            other.stdin.write('quit\n')
            other.stdin.flush()
            wait_until(lambda: all(w['id'] != other_id
                                   for w in json.loads(ipc('query', '--windows'))), 5,
                       lambda: ipc('query', '--windows'))
        if case == 'workspace-focus':
            command('keyboard-keepalive')
            window = next(w for w in json.loads(ipc('query', '--windows'))
                          if w['app_id'] == 'desktop-protocol-test')
            origin = window['monitor']['name'] + '/' + window['desktop']['name']
            ipc('node', '-f', window['id'])
            ipc('monitor', '-a', 'focus-empty')
            # A container with an empty focused leaf must still find a window.
            ipc('desktop', '--add-void', 'focused')
            ipc('node', '-f', 'biggest.~window')
            for floating in (False, True):
                if floating:
                    window = next(w for w in json.loads(ipc('query', '--windows'))
                                  if w['app_id'] == 'desktop-protocol-test')
                    ipc('node', window['id'], '-t', 'floating')
                ipc('desktop', '-f', 'focus-empty')
                command('keyboard-assert-none')
                assert not any(w['focused'] for w in json.loads(ipc('query', '--windows')))
                ipc('desktop', '-f', origin)
                command('layer-assert-main')
                window = next(w for w in json.loads(ipc('query', '--windows'))
                              if w['app_id'] == 'desktop-protocol-test')
                assert window['visible'] and window['focused'], window
            # Selecting an already visible workspace on another monitor also
            # transfers keyboard focus.
            ipc('desktop', '-f', 'focus-empty')
            ipc('desktop', '-r')
            command('layer-assert-main')
            ipc('monitor', '-f', 'next')
            ipc('desktop', '-f', origin)
            command('layer-assert-main')
            command('keyboard-release')
        if case == 'foreign-idle':
            command('foreign-idle')
            assert 'foreign-idle: round 1 title=0 app_id=0 done=0' in client_log.read_text()
        if case == 'foreign-parent':
            command('foreign-parent')
        if case == 'gamma':
            command('gamma')
        if case == 'wlr-clipboard':
            command('wlr-clipboard')
        if case in ('all', 'clipboard'):
            command('clipboard')
        if case in ('all', 'primary'):
            command('primary')
        if case == 'fractional-scale':
            # 1.5 is sent as 180/120; the logical size follows the scale.
            ipc('monitor', 'HEADLESS-1', '--scale', '1.5')
            monitor = next(m for m in json.loads(ipc('query', '-M', '--json'))
                           if m['name'] == 'HEADLESS-1' or m.get('connector') == 'HEADLESS-1')
            print('monitor', monitor)
            assert abs(monitor['scale'] - 1.5) < 1e-6, monitor
        if case in ('subsurface', 'viewport', 'fractional-scale', 'single-pixel', 'alpha', 'presentation', 'decoration', 'kde-decoration'):
            command(case)
        if case == 'decoration':
            # A client that is killed, or that exits, leaves its window and its decoration to the
            # compositor. The client of this case destroyed the decoration first (shale-wkgf).
            for end in ('kill', 'quit'):
                other, other_log = start('DESKTOP_PROTOCOL_CLIENT_BIN', end)
                wait_for(other, other_log, 'ready')
                other.kill() if end == 'kill' else other.communicate('quit\n', timeout=5)
                wait_until(lambda: len(json.loads(ipc('query', '--windows'))) == 1, 5, end)
        if case == 'fractional-scale':
            assert 'preferred-scale=180\n' in client_log.read_text(), client_log.read_text()[-2000:]
        if case in ('all', 'cursor-shape'):
            command('cursor-shape')
        if case in ('all', 'foreign-controls'):
            command('foreign-controls')
            # A window picker still owns exclusive focus when its activation
            # request arrives; its layer-state commit can follow that request.
            command('keyboard-keepalive')
            window = next(w for w in json.loads(ipc('query', '--windows'))
                          if w['app_id'] == 'desktop-protocol-test')
            origin = ipc('query', '-D', '-d', 'focused').strip()
            ipc('monitor', '-a', 'picker-target')
            # Tiled and floating, whose ownership is outside BSP. pointer_focus_contract has `node -f`.
            for state, target in (('tiled', 'picker-target'), ('floating', origin)):
                ipc('node', window['id'], '-t', state)
                before = ipc('query', '-D', '-d', 'focused').strip()
                command('layer-picker')
                ipc('node', window['id'], '-d', 'focused/' + target)
                command('foreign-activate')
                command('layer-assert-self')
                assert ipc('query', '-D', '-d', 'focused').strip() == before
                command('layer-none')
                assert ipc('query', '-D', '-d', 'focused').strip() == target
                selected = next(w for w in json.loads(ipc('query', '--windows'))
                                if w['id'] == window['id'])
                assert selected['visible'] and selected['focused'], selected
                assert selected['state'] == state, selected
            # A click in a taskbar shows a window that the hidden flag hides (shale-fhid).
            ipc('node', window['id'], '-g', 'hidden=on')
            command('foreign-activate')
            selected = next(w for w in json.loads(ipc('query', '--windows'))
                            if w['id'] == window['id'])
            assert selected['visible'] and selected['focused'], selected
            assert not json.loads(ipc('query', '-T', '-n', window['id']))['root']['flags'], 'still hidden'
            command('keyboard-release')
            # A taskbar maximizes a tiled window: the user asked. Restored under its fullscreen, it has its
            # space back at once (shale-4lg3).
            beside, _ = start('HEADLESS_CLIENT_BIN', 'beside', {'SHALE_HEADLESS_APP_ID': 'beside'})
            def rects():
                return {w['app_id']: w['rectangle'] for w in json.loads(ipc('query', '--windows'))}
            wait_until(lambda: 'beside' in rects(), 5, 'the window beside')
            ipc('node', next(w['id'] for w in json.loads(ipc('query', '--windows')) if w['app_id'] == 'desktop-protocol-test'), '-t', 'tiled')
            tiled = rects()
            command('foreign-maximize')
            assert rects()['beside'] != tiled['beside'], rects()
            command('fullscreen')
            command('unmaximize')
            assert rects()['beside'] == tiled['beside'], rects()
            command('unfullscreen')
            assert rects() == tiled, rects()
            beside.kill()
            wait_until(lambda: 'beside' not in rects(), 5, 'the window beside closes')
        if case in ('all', 'foreign'):
            command('foreign')
        if case in ('all', 'xdg-shell'):
            def client_fullscreen():
                command('status')
                return [l for l in client_log.read_text().splitlines() if l.startswith('state fullscreen=')][-1]
            command('fullscreen')
            command('fullscreen')
            wait_until(lambda: client_fullscreen().startswith('state fullscreen=1'), 5, client_fullscreen)
            command('unfullscreen')
            command('unfullscreen')
            wait_until(lambda: client_fullscreen().startswith('state fullscreen=0'), 5, client_fullscreen)
            assert json.loads(ipc('query', '-T'))['root']['state'] == 'tiled'
            ipc('node', '-c')
            wait_for(client, client_log, 'close-request')
            time.sleep(2.2)  # nothing happens: the client ignores close-request and must survive the compositor's grace period
            assert client.poll() is None
            assert 'desktop-protocol-test' in ipc('query', '-T')
            command('fullscreen')
            command('unfullscreen')
        if case in ('all', 'power'):
            monitors_before = json.loads(ipc('query', '-M', '--json'))
            command('off')
            monitors_off = json.loads(ipc('query', '-M', '--json'))
            assert len(monitors_off) == len(monitors_before)
            assert {m['id'] for m in monitors_off} == {m['id'] for m in monitors_before}
            command('on')
            assert json.loads(ipc('query', '-M', '--json')) == monitors_before
        if case in ('all', 'idle'):
            command('fullscreen')
            command('inhibit')
            command('watchidle')
            time.sleep(.5)  # nothing happens: an inhibited idle notifier must not fire
            assert 'idle-idled' not in client_log.read_text()
            ipc('monitor', 'HEADLESS-1', '-a', 'idle-other')
            ipc('desktop', '-f', 'idle-other')
            wait_for(client, client_log, 'idle-idled')
            ipc('desktop', '-f', '^1')
            wait_for(client, client_log, 'idle-resumed')
            before = client_log.read_text().count('idle-idled')
            command('uninhibit')
            def idled_again():
                assert client.poll() is None, client_log.read_text()[-4000:]
                return client_log.read_text().count('idle-idled') > before
            wait_until(idled_again, 5, lambda: client_log.read_text())
        if case in ('all', 'bell'):
            other, other_log = start('HEADLESS_CLIENT_BIN', 'bell-focus',
                                    {'SHALE_HEADLESS_APP_ID': 'bell-focus'})
            wait_for(other, other_log, 'mapped')
            command('bell')
            def target_nodes(value):
                if isinstance(value, dict):
                    if (value.get('client') or {}).get('app_id') == 'desktop-protocol-test':
                        yield value
                    for child in value.values():
                        yield from target_nodes(child)
                elif isinstance(value, list):
                    for child in value:
                        yield from target_nodes(child)
            targets = list(target_nodes(json.loads(ipc('query', '-T'))))
            assert targets and any('urgent' in target['flags'] for target in targets), targets
            other.terminate()
            other.wait(timeout=3)
        if case in ('all', 'registry'):
            command('registry')
        if case in ('all', 'layer-focus'):
            # The open animation scales the layer node after the pointer entered it,
            # so the click hit-test can miss (shale-3sw). This case tests focus, not animation.
            ipc('config', 'animation.layer.protocol-layer-test', 'none')
            command('keyboard-keepalive')
            window = next(w for w in json.loads(ipc('query', '--windows')) if w['app_id'] == 'desktop-protocol-test')
            command('layer-demand')
            reserved = next(w for w in json.loads(ipc('query', '--windows')) if w['app_id'] == 'desktop-protocol-test')
            assert reserved['rectangle']['y'] >= 40, reserved
            ipc('node', '-f', window['id'])
            command('layer-assert-main')
            command('layer-exclusive')
            ipc('node', '-f', window['id'])
            command('layer-assert-self')
            command('layer-none')
            command('keyboard-release')
        if case in ('layer-animated', 'layer-moved'):
            ipc('config', 'animation.layer.protocol-layer-test', 'slow-open')
            command('keyboard-keepalive')
            origin = next(m for m in json.loads(ipc('query', '-M', '--json'))
                          if m['connector'] == 'HEADLESS-1')['rectangle']['x']
            command('layer-animated %d' % origin)
            if case == 'layer-moved':
                command('layer-push')
            command('layer-none')
            command('keyboard-release')
        if case == 'initial-fullscreen':
            command('status')
            assert 'state fullscreen=1' in client_log.read_text()
            command('unfullscreen')
            assert next(w for w in json.loads(ipc('query', '--windows')) if w['app_id'] == 'desktop-protocol-test')['state'] == 'tiled'
        if case in initial_maximized:
            assert next(w for w in json.loads(ipc('query', '--windows')) if w['app_id'] == 'desktop-protocol-test')['state'] == initial_maximized[case]
            command('restored')
        if case == 'fullscreen-output':
            command('fullscreen-output')
            expected = next(line.split('=', 1)[1] for line in client_log.read_text().splitlines() if line.startswith('fullscreen-output-origin='))
            x, y = map(int, expected.split(','))
            window = next(w for w in json.loads(ipc('query', '--windows')) if w['app_id'] == 'desktop-protocol-test')
            assert (window['rectangle']['x'], window['rectangle']['y']) == (x, y), window
            command('fullscreen-output')
            command('unfullscreen')
            # From fullscreen on the other output: its place there ends (shale-4lg3).
            other = next(m for m in json.loads(ipc('query', '-M', '--json')) if m['rectangle']['x'] != x)
            ipc('node', window['id'], '-m', other['name'], '-t', 'fullscreen')
            command('fullscreen-output')
            window = next(w for w in json.loads(ipc('query', '--windows')) if w['app_id'] == 'desktop-protocol-test')
            assert window['rectangle']['x'] == x, window
            command('unfullscreen')
            assert next(w for w in json.loads(ipc('query', '--windows')) if w['app_id'] == 'desktop-protocol-test')['state'] == 'tiled'
        if case in ('all', 'window-state'):
            # A client's maximize is for a floating window, and a state that the user sets ends it (shale-qxry).
            def main():
                return next(w for w in json.loads(ipc('query', '--windows')) if w['app_id'] == 'desktop-protocol-test')
            def bordered():
                box, frame = main()['rectangle'], capture(env, 'HEADLESS-1')
                x, y, middle = box['x'] % 1280, box['y'] + box['height'] // 2, box['width'] // 2
                return pixel(frame, x, y) == pixel(frame, x + box['width'] - 1, y) != pixel(frame, x + middle, y)
            tiled = main()
            command('maximize-refused')
            assert main() == tiled, main()
            command('fullscreen')
            command('maximize-refused')
            command('unfullscreen')
            assert main() == tiled, main()
            ipc('node', tiled['id'], '-t', 'floating')
            floating = main()
            command('maximize')
            command('maximize')
            assert main()['rectangle'] != floating['rectangle'], main()
            wait_until(bordered, 3, 'the border of the maximized window')
            command('fullscreen')
            command('unfullscreen')
            command('maximized')
            command('unmaximize')
            assert main() == floating, main()
            wait_until(bordered, 3, 'the border of the restored window')
            for state in ('floating', 'pseudo_tiled', 'fullscreen', 'tiled'):
                ipc('node', tiled['id'], '-t', 'floating')
                command('maximize')
                ipc('node', tiled['id'], '-t', state)
                command('restored')
                assert main()['state'] == state, (state, main())
                if state in ('floating', 'tiled'):
                    assert main() == {'floating': floating, 'tiled': tiled}[state], (state, main())
            assert json.loads(ipc('query', '-T'))['root']['state'] == 'tiled'
            windows = json.loads(ipc('query', '--windows'))
            target = next(w for w in windows if w['app_id'] == 'desktop-protocol-test')
            command('minimize')
            windows = json.loads(ipc('query', '--windows'))
            assert not next(w for w in windows if w['app_id'] == 'desktop-protocol-test')['visible']
            owner = ipc('query', '-d', 'focused', '-D').strip()
            ipc('monitor', 'HEADLESS-1', '-a', 'minimized-other')
            ipc('desktop', '-f', 'minimized-other')
            ipc('desktop', '-f', owner)
            windows = json.loads(ipc('query', '--windows'))
            assert not next(w for w in windows if w['app_id'] == 'desktop-protocol-test')['visible']
            # Explicit focusing restores a minimized window.
            ipc('node', '-f', target['id'])
            assert next(w for w in json.loads(ipc('query', '--windows')) if w['app_id'] == 'desktop-protocol-test')['visible']
        if case in ('all', 'popup'):
            client.stdin.write('popup\n')
            client.stdin.flush()
            wait_for(client, client_log, 'popup-again')
            def popups_drawn():  # half transparent: 240x160 and 40x40 in it, each with its own grey
                data = capture(env, 'HEADLESS-1')[2]
                areas = Counter(zip(data[::3], data[1::3], data[2::3])).values()
                return {240 * 160 - 40 * 40, 40 * 40} <= set(areas)
            wait_until(popups_drawn, 5, 'the popup and the nested popup that come again')
            command('popup')
        if case == 'menu-grab':
            # A menu keeps the keyboard until the focus goes to another surface (shale-m1dp).
            command('keyboard-keepalive')
            home = ipc('query', '-d', 'focused', '-D').strip()
            ipc('monitor', 'HEADLESS-1', '-a', 'away', 'empty')
            ipc('config', 'animation.profile', 'none')

            def window(app):
                return next((w for w in json.loads(ipc('query', '--windows')) if w['app_id'] == app), None)

            def pointer(text):
                subprocess.run([env['INPUT_DRIVER_BIN']], input=text + 'quit\n', env=env, text=True,
                               check=True, capture_output=True)
            main = window('desktop-protocol-test')
            box = main['rectangle']
            menu_x, menu_y = box['x'] + box['width'] // 2 - 40, box['y'] + box['height'] // 2 - 40
            click = f'move {menu_x} {menu_y} 2560 720\nbutton 1\nbutton 0\n'

            command('menu')
            ipc('node', main['id'], '-f')
            command('menu-open')  # its own window
            ipc('rule', '-a', 'menu-other', 'desktop=away')
            start('HEADLESS_CLIENT_BIN', 'other', {'SHALE_HEADLESS_APP_ID': 'menu-other'})
            wait_until(lambda: window('menu-other'), 5, 'the other window')
            command('menu-open')  # a new window without the focus
            ipc('config', 'focus_follows_pointer', 'true')
            pointer(f'move {box["x"] + 5} {box["y"] + 5} 2560 720\n' + click)
            command('menu-open')  # the pointer on the menu
            command('layer-assert-main')

            other = window('menu-other')['id']
            for args, back in ((('desktop', '-f', 'empty'), True), (('desktop', '-f', 'away'), True),
                               (('node', other, '-f'), True), (('layer-demand', 'layer-exclusive'), False)):
                if back:
                    ipc(*args)
                    command('keyboard-assert-none')
                else:
                    for text in args:
                        command(text)
                command('menu-closed')
                if back:
                    ipc('desktop', '-f', home)
                else:
                    command('layer-none')
                command('layer-assert-main')
                command('menu')
            # The menu of a window without the focus: a click on it moves the focus, not the menu.
            ipc('node', other, '-d', home)
            command('menu-open')
            ipc('node', other, '-f')
            command('menu-closed')
            command('menu')
            box = window('desktop-protocol-test')['rectangle']
            menu_x, menu_y = box['x'] + box['width'] // 2 - 40, box['y'] + box['height'] // 2 - 40
            pointer(f'move {menu_x} {menu_y} 2560 720\nbutton 1\nbutton 0\n')
            command('layer-assert-main')
            command('menu-open')
            ipc('node', main['id'], '-t', 'floating')
            command('menu-open')
            ipc('scratchpad', 'move', 'probe')
            command('menu-closed')
            ipc('scratchpad', 'toggle', 'probe')
            command('layer-assert-main')
            command('menu')
            ipc('scratchpad', 'toggle', 'probe')
            command('keyboard-assert-none')
            command('menu-closed')
        if case == 'urgency':
            target = json.loads(ipc('query', '-T'))['root']['id']
            def target_node():
                def walk(value):
                    if isinstance(value, dict):
                        if value.get('id') == target and 'flags' in value:
                            return value
                        for child in value.values():
                            found = walk(child)
                            if found:
                                return found
                    elif isinstance(value, list):
                        for child in value:
                            found = walk(child)
                            if found:
                                return found
                return walk(json.loads(ipc('query', '-n', target, '-T')))
            other, other_log = start('HEADLESS_CLIENT_BIN', 'other')
            wait_for(other, other_log, 'mapped')
            wait_until(lambda: any(w['focused'] and w['app_id'] != 'desktop-protocol-test'
                                   for w in json.loads(ipc('query', '--windows'))), 5, 'other window focused')
            ipc('config', 'urgent_border_color', '#E5533D')
            ipc('config', 'focused_border_color', '#3366CC')
            ipc('node', target, '-g', 'urgent=on')
            assert 'urgent' in target_node()['flags']
            box = target_node()['rectangle']
            def urgent_border_drawn():
                return pixel(capture(env), box['x'] + 1, box['y'] + box['height'] // 2) == (229, 83, 61)
            wait_until(urgent_border_drawn, 5, lambda: ('urgent border', box))
            # Click acknowledges urgency; the wire client verifies real input.
            command('virtual-pointer')
            assert 'urgent' not in target_node()['flags']
            # Repeated focus of the already focused window also acknowledges it.
            ipc('node', target, '-g', 'urgent=on')
            ipc('node', '-f', target)
            assert 'urgent' not in target_node()['flags']
            # A real keyboard binding follows the same focus path.
            focus_script = Path(runtime) / 'focus-target.sh'
            focus_script.write_text('#!/bin/sh\nexec "' + env['SHALEC_BIN'] + '" node -f ' + target + '\n')
            focus_script.chmod(0o700)
            ipc('node', target, '-g', 'urgent=on')
            subprocess.run([env['INPUT_DRIVER_BIN']], input='key 30 1\nkey 30 0\nquit\n',
                           env=env, text=True, check=True, capture_output=True)
            wait_until(lambda: 'urgent' not in target_node()['flags'], 5, 'urgent cleared by key binding')
            # A denied activation while already focused must not re-arm urgency.
            command('activation-no-serial')
            command('activate')
            assert 'urgent' not in target_node()['flags']
            owner = ipc('query', '-d', 'focused', '-D').strip()
            ipc('monitor', 'HEADLESS-1', '-a', 'urgency-other')
            ipc('desktop', '-f', 'urgency-other')
            command('activation-no-serial')
            command('activate')
            assert ipc('query', '-d', 'focused', '-D').strip() == 'urgency-other'
            # Hidden node still belongs to the original desktop tree.
            tree = json.loads(ipc('query', '-n', target, '-T'))
            def flags_in(value):
                if isinstance(value, dict):
                    if value.get('id') == target and 'flags' in value:
                        return value['flags']
                    for child in value.values():
                        result = flags_in(child)
                        if result is not None:
                            return result
                if isinstance(value, list):
                    for child in value:
                        result = flags_in(child)
                        if result is not None:
                            return result
            assert 'urgent' in flags_in(tree)
            command('workspace-assert-urgent')
            ipc('desktop', '-f', owner)
            ipc('node', '-f', target)
            assert 'urgent' not in target_node()['flags']
            command('workspace-assert-not-urgent')
            print('PASS: attention pixels, click/keyboard focus acknowledgement, focused and denied/background activation')
        if case in ('all', 'activation'):
            owner = ipc('query', '-d', 'focused', '-D').strip()
            command('virtual-pointer')
            command('activation-token')
            ipc('monitor', 'HEADLESS-1', '-a', 'activation-other')
            ipc('desktop', '-f', 'activation-other')
            command('activate')
            assert ipc('query', '-d', 'focused', '-D').strip() == owner
            ipc('desktop', '-f', 'activation-other')
            command('activate')
            assert ipc('query', '-d', 'focused', '-D').strip() == 'activation-other'
            command('activation-no-serial')
            command('activate')
            assert ipc('query', '-d', 'focused', '-D').strip() == 'activation-other'
            ipc('desktop', '-f', owner)
        if case == 'under-fullscreen':
            # A new window under a fullscreen one waits there, without the keyboard (shale-059y).
            def windows():
                return {w['app_id']: w for w in json.loads(ipc('query', '--windows'))}

            def focused():
                return [w['app_id'] or w['title'] for w in windows().values() if w['focused']]

            def opens(app, want, extra=None):
                proc, log = start('HEADLESS_CLIENT_BIN', app, {'SHALE_HEADLESS_APP_ID': app} | (extra or {}))
                wait_for(proc, log, 'child-mapped' if extra else 'mapped')
                assert focused() == [want], (app, focused())
                return proc
            main = 'desktop-protocol-test'
            command('virtual-pointer')
            command('activation-token')
            # Nor does a window that its rule hides get it (shale-fhid).
            ipc('rule', '-a', 'unseen', 'hidden=true')
            opens('unseen', main)
            ipc('node', windows()[main]['id'], '-t', 'fullscreen')
            opens('tiled', main)
            ipc('rule', '-a', 'floats', 'state=floating')
            opens('floats', main)
            command('activated-window')
            assert focused() == [main] and windows()['activated']['visible'], windows()
            node = json.loads(ipc('query', '-T', '-n', windows()['activated']['id']))['root']
            assert node['flags'] == ['urgent'], node
            # In front of it: another fullscreen window, and a dialog of that one.
            ipc('rule', '-a', 'full', 'state=fullscreen')
            full = opens('full', 'shale-contract-test-child', {'SHALE_HEADLESS_CHILD': '1'})
            full.terminate()
            wait_until(lambda: focused() == [main], 5, focused)
            opens('full', 'full')
            ipc('node', windows()['tiled']['id'], '-f')
            assert focused() == ['tiled'], focused()  # an explicit focus is not changed
        if case == 'parked-focus':
            # Nothing gives the focus to a window or desktop whose screen is gone (shale-abk6.7).
            def windows():
                return {w['app_id']: w for w in json.loads(ipc('query', '--windows'))}

            def focused():
                return [app for app, w in windows().items() if w['focused']]

            def screens():
                return sorted(m['connector'] for m in json.loads(ipc('query', '-M', '--json')) if m['enabled'])

            def unplug(left):
                compositor.send_signal(signal.SIGHUP)
                wait_until(lambda: screens() == left, 5, screens)

            def opens(app):
                proc, log = start('HEADLESS_CLIENT_BIN', app, {'SHALE_HEADLESS_APP_ID': app})
                wait_for(proc, log, 'mapped')
                return proc

            def closes(proc, app):
                proc.terminate()
                wait_until(lambda: app not in windows(), 5, windows)

            def refused(*args):
                result = subprocess.run([env['SHALEC_BIN'], *args], env=env, text=True,
                                        capture_output=True, timeout=5)
                assert result.returncode != 0 and 'monitor has no output' in result.stderr, (args, result)

            def urgent():
                return '"urgent"' in ipc('query', '-T', '-n', target)

            def activate():
                command('activate')
                wait_until(urgent, 5, 'the refused window is urgent')

            main = 'desktop-protocol-test'
            target = windows()[main]['id']
            side = next(m for m in json.loads(ipc('query', '-M', '--json')) if m['connector'] == 'HEADLESS-2')
            ipc('group', '-r', 'side', ':'.join(side['identity'][k] for k in ('make', 'model', 'serial')))
            ipc('group', '--policy', 'side', 'park')
            command('virtual-pointer')
            ipc('node', target, '-m', 'HEADLESS-2')
            ipc('monitor', '-f', 'HEADLESS-2')
            ipc('desktop', '-n', 'shown')
            ipc('monitor', 'HEADLESS-2', '-a', 'aside', 'unused')
            ipc('node', '-i')
            def leaves(node):
                return leaves(node['first_child']) + leaves(node['second_child']) if 'first_child' in node else [node]
            tree = json.loads(ipc('query', '-T', '-d', 'focused'))['root']
            empty = next(leaf['id'] for leaf in leaves(tree) if not leaf.get('client'))
            closing = opens('closing')
            ipc('node', '-f', target)  # only the window with the focus gets a token
            command('activation-token')
            ipc('node', '-f', windows()['closing']['id'])
            unplug(['HEADLESS-1'])
            asked = {
                'xdg-activation': activate,
                'taskbar': lambda: command('foreign-activate'),
                'node -f': lambda: refused('node', '-f', target),
                'node -f, an empty leaf': lambda: refused('node', '-f', empty),
                'desktop -f, the shown one': lambda: refused('desktop', '-f', 'shown'),
                'desktop -f, a hidden one': lambda: refused('desktop', '-f', 'aside'),
            }
            rows = {'the remembered window there closes': lambda: closes(closing, 'closing')} | asked | {
                'desktop -r there': lambda: ipc('desktop', 'unused', '-r'),
                'the focused window moves there': lambda: ipc('node', '-m', 'HEADLESS-2'),
                'the focused window drops there': lambda: ipc('node', '-D', target, 'east'),
                'the focused window swaps there': lambda: ipc('node', '-s', target),
            }
            failed = []
            for number, (name, row) in enumerate(rows.items()):
                try:
                    if name.startswith('the focused'):
                        opens('goes%d' % number)
                    row()
                    lost = [app for app, w in windows().items()
                            if w['focused'] and w['monitor']['name'] != 'HEADLESS-1']
                    assert not lost, ('focus on a parked window', lost)
                    app = 'new%d' % number
                    proc = opens(app)
                    new = windows()[app]
                    assert new['visible'] and new['monitor']['name'] == 'HEADLESS-1', new
                    assert focused() == [app], focused()
                    closes(proc, app)
                except AssertionError as error:
                    failed.append((name, str(error)[:300]))
                    ipc('monitor', '-f', 'HEADLESS-1')
            assert not failed, json.dumps(failed, indent=1)
            # A modal dialog there does not keep the focus from its parent on a live screen.
            command('activated-window')
            command('dialog-parent')
            command('dialog')
            ipc('node', windows()[main]['id'], '-m', 'HEADLESS-2')
            ipc('node', '-f', windows()['activated']['id'])
            assert focused() == ['activated'], windows()
            command('undialog')
            # No screen at all: nobody has the focus, and the next screen brings it back.
            def focus_is_seen():
                return [(w['visible'], w['monitor']['name']) for w in windows().values()
                        if w['focused']] == [(True, 'HEADLESS-1')]
            ipc('monitor', 'HEADLESS-1', '-a', 'spare')
            ipc('desktop', '-f', 'spare')
            unplug([])
            for name, row in asked.items():
                if name != 'xdg-activation':  # a token works once
                    row()
                assert focused() == [], (name, focused())
            ipc('desktop', 'spare', '-r')
            opens('dark')
            assert focused() == [], focused()
            compositor.send_signal(signal.SIGUSR2)
            wait_until(focus_is_seen, 5, windows)
            # The same with another screen than the one that left last.
            compositor.send_signal(signal.SIGUSR2)
            wait_until(lambda: len(screens()) == 2, 5, screens)
            ipc('monitor', 'HEADLESS-1', '--enabled', 'false')
            unplug([])
            refused('node', '-f', windows()['dark']['id'])
            ipc('monitor', 'HEADLESS-1', '--enabled', 'true')
            wait_until(focus_is_seen, 5, windows)
        if case in ('all', 'transient-seat', 'transient-animated'):
            before = ipc('query', '-M', '--json')
            command('transient-seat')
            assert ipc('query', '-M', '--json') == before
        if case == 'transient-cursor':
            # The pointer is at 600,320 and the cursor is a red square from there.
            def cursor_is(size):
                frame = capture(env)
                red = [pixel(frame, 600 + at, 320 + at) == (255, 0, 0) for at in (10, 30)]
                return red == [size > 10, size > 30]
            for step, size in ((['transient-cursor'], 24), (('config', 'cursor.size', '48'), 48),
                               (['transient-cursor-hide'], 0), (('config', 'cursor.size', '24'), 0)):
                (command if len(step) == 1 else ipc)(*step)
                wait_until(lambda: cursor_is(size), 3, f'{step}: a cursor of {size}')
        if case in ('all', 'toplevel-drag'):
            command('toplevel-drag-unmapped')
            command('toplevel-drag')
            windows = json.loads(ipc('query', '--windows'))
            target = next(w for w in windows if w['app_id'] == 'desktop-protocol-test')
            assert target['state'] == 'floating', target
            # The focus changes in a drag, and the keyboard is there after it. First the desktop of the
            # window leaves the screen, and a cancel takes the window back there; then a drop.
            owner = target['desktop']['name']
            ipc('monitor', 'HEADLESS-1', '-a', 'drag-away')

            def dragged():
                return next(w for w in json.loads(ipc('query', '--windows')) if w['id'] == target['id'])

            def held(drag, *changes):
                before = client_log.read_text().count('held ')
                client.stdin.write(drag + '\n')
                client.stdin.flush()
                wait_until(lambda: client_log.read_text().count('held ') > before, 5, drag)
                for change in changes:
                    ipc(*change)
                command(drag)
            command('keyboard-keepalive')
            away = ('desktop', '-f', 'drag-away')
            for changes in ([away], [('node', target['id'], '-d', 'drag-away'), away]):  # then it has the focus
                held('toplevel-drag-cancel', *changes)
                wait_until(lambda: dragged()['desktop']['name'] == owner and not dragged()['visible'],
                           2, dragged)
                command('keyboard-assert-none')
                ipc('desktop', '-f', owner)
                assert dragged()['visible'], dragged()
            # A drop that no window accepts: the window stays where it is.
            held('toplevel-drag-refused')
            wait_until(lambda: (dragged()['rectangle']['x'], dragged()['rectangle']['y']) == (12, 12), 2, dragged)
            assert dragged()['state'] == 'floating', dragged()
            ipc('node', target['id'], '-d', owner)
            held('toplevel-drag-drop', ('node', target['id'], '-f'))
            command('keyboard-release')
        if case in ('all', 'drag-drop'):
            command('drag-drop')
        if case == 'drag-invalid':
            command('drag-invalid')
        if case in ('all', 'pacing'):
            command('pacing')
            print(next(line for line in client_log.read_text().splitlines() if line.startswith('pacing:')))
        if case in ('all', 'workspace'):
            command('workspace-create')
            assert 'protocol-workspace' in ipc('query', '-D')
            command('workspace-activate')
            assert ipc('query', '-d', 'focused', '-D').strip() == 'protocol-workspace'
            command('workspace-assign')
            command('workspace-remove')
            assert 'protocol-workspace' not in ipc('query', '-D')
        if case in ('all', 'tearing'):
            assert ipc('config', 'render.allow_tearing').strip() == 'false'
            ipc('config', 'render.allow_tearing', 'true')
            command('fullscreen')
            command('tearing')
            command('unfullscreen')
            ipc('config', 'render.allow_tearing', 'false')
        if case in ('all', 'input-method'):
            ime, ime_log = start('DESKTOP_PROTOCOL_CLIENT_BIN', 'ime', {'SHALE_IME_TEST': '1'})
            wait_for(ime, ime_log, 'ime-ready')
            command('text-input')
            wait_for(ime, ime_log, 'ime-context-relayed')
            wait_for(client, client_log, 'text-commit=世界')
            wait_for(client, client_log, 'text-preedit-ok')
            wait_for(client, client_log, 'text-delete-ok')
            assert 'text-commit=stale' not in client_log.read_text()
            wait_for(ime, ime_log, 'ime-popup-rectangle')
            # The cursor rectangle counts from the corner of the buffer, 20 px outside the window
            # when a shadow is cropped off: the popup starts 10 px left of the window, 20 px down.
            ipc('node', '-t', 'floating')
            command('geometry-pattern')
            command('geometry-redraw')  # its size counts now, also if the pattern came before the floating size

            def popup_placed():
                shot = capture(env)
                corner = shot[2].find(bytes((255, 0, 0)) * 8) // 3
                left, top = corner % shot[0], corner // shot[0]
                outside, edge, above, inside = (pixel(shot, left + x, top + y) for x, y in
                                                ((-12, 22), (-8, 22), (5, 18), (5, 22)))
                return outside != edge and above == (255, 0, 0) != inside
            wait_until(popup_placed, 5, 'the input method popup at the text cursor')
            ipc('node', '-t', 'tiled')
            command('ime-keyboard')
            wait_for(ime, ime_log, 'ime-keys=2')
            keys, _ = start('INPUT_DRIVER_BIN', 'ime-held-key')
            print('key 30 1', file=keys.stdin, flush=True)
            wait_for(ime, ime_log, 'ime-keys=3')
            other, other_log = start('HEADLESS_CLIENT_BIN', 'ime-other-focus', {
                'SHALE_HEADLESS_APP_ID': 'ime-other-focus', 'SHALE_HEADLESS_POINTER': 'log', 'WAYLAND_DEBUG': 'client'})
            wait_for(other, other_log, 'mapped')
            wait_for(ime, ime_log, 'ime-inactive')
            command('text-focus')
            assert 'text-commit=unfocused' not in client_log.read_text()
            ime.terminate()
            ime.wait(timeout=3)
            # The input method got the press: no other window hears of that key (shale-bfq7).
            print('key 30 0\nkey 31 1\nkey 31 0', file=keys.stdin, flush=True)
            wait_for(other, other_log, ', 31, 0)')
            heard = re.findall(r'wl_keyboard#\d+\.(?:enter|key)\(.*?(\d+, \d|array\[\d+\])\)', other_log.read_text())
            assert heard == ['array[0]', '31, 1', '31, 0'], heard
            for client_of_case in (other, keys):
                client_of_case.terminate()
                client_of_case.wait(timeout=3)
            command('untext-input')
        if case in ('all', 'text-input'):
            command('text-input')
            other, other_log = start('HEADLESS_CLIENT_BIN', 'text-focus', {'SHALE_HEADLESS_APP_ID': 'text-focus'})
            wait_for(other, other_log, 'mapped')
            command('text-focus')
            assert 'text-focus enters=1 leaves=1' in client_log.read_text()
            other.terminate()
            other.wait(timeout=3)
            command('untext-input')
        if case in ('all', 'color-management'):

            command('color-management')
        if case in ('all', 'export-dmabuf'):
            command('export-dmabuf')
            print(next(line for line in client_log.read_text().splitlines() if line.startswith('DMA-BUF export:')))
        if case in ('all', 'legacy-drm'):
            command('legacy-drm')
        if case in ('all', 'dmabuf'):
            command('dmabuf')
            print(next(line for line in client_log.read_text().splitlines()
                       if line.startswith('dmabuf-globals=')))
        if case in ('all', 'output-scale'):
            before = json.loads(ipc('query', '-M', '--json'))
            events_path = Path(runtime) / 'monitor-geometry.out'
            with open(events_path, 'w') as stream:
                events = subprocess.Popen([env['SHALEC_BIN'], 'subscribe', 'monitor_geometry'], env=env,
                                          stdout=stream, stderr=subprocess.STDOUT)
            processes.append(events)
            # As subscribe_ready in contract/lib.sh: the query after the sent request sees the subscription.
            wait_until(lambda: int(re.search(r'wchar: (\d+)', Path(f'/proc/{events.pid}/io').read_text())[1]) > 4,
                       5, 'the subscribe request')
            ipc('query', '-M')
            command('output-scale')
            assert json.loads(ipc('query', '-M', '--json')) == before
            # One event for each applied scale (1.5, 2, 1); the test requests send none.
            sizes = [line.split()[2].split('+')[0] for line in events_path.read_text().splitlines()]
            assert sizes == ['853x480', '640x360', '1280x720'], events_path.read_text()
        if case in ('all'):
            command('virtual-keyboard')
        if case in ('all', 'icon'):
            command('icon')
            ipc('overview')
            time.sleep(.15)  # no IPC state shows the overview animation; give it time to run before the toggle back
            command('unicon')
            ipc('overview')
        if case == 'dialog-default':
            # Toolkits can create xdg-dialog for every toplevel without
            # setting modal. Neither construction nor unset should float it.
            assert json.loads(ipc('query', '-T'))['root']['state'] == 'tiled'
            command('undialog')
            assert json.loads(ipc('query', '-T'))['root']['state'] == 'tiled'
            command('bare-dialog')
            assert json.loads(ipc('query', '-T'))['root']['state'] == 'tiled'
            command('undialog')
            assert json.loads(ipc('query', '-T'))['root']['state'] == 'tiled'
            command('dialog')
            assert json.loads(ipc('query', '-T'))['root'] is None
            command('undialog')
        if case in ('all', 'dialog'):
            command('dialog')
            assert json.loads(ipc('query', '-T'))['root'] is None
            command('undialog')
        if case in ('all', 'shortcuts'):
            ipc('wm', '--bind', 'a', '--', env['SHALEC_BIN'], 'config', 'border_width', '17')
            command('shortcuts')
            time.sleep(.1)  # nothing happens: the inhibited binding must not run
            assert ipc('config', 'border_width').strip() == '2'
            ipc('wm', '--unbind', 'a')
        if case in ('all', 'virtual-keyboard'):
            command('virtual-keyboard')
        if case in ('all', 'virtual-pointer'):
            command('virtual-pointer')
        if case in ('all', 'content-type'):
            command('content-type')
        client.stdin.write('quit\n')
        client.stdin.flush()
        assert client.wait(timeout=5) == 0, client_log.read_text()[-4000:]
        ipc('wm', '-q')
        assert compositor.wait(timeout=5) == 0, log.read_text()[-4000:]
        print('desktop protocol case ' + case + ': PASS (including clean compositor exit)')
    except BaseException:
        for proc, path in [(p, Path(runtime) / n) for p, n in
                           zip(processes, ['compositor.log', 'client.log'])]:
            if path.exists():
                print(path.name + ':\n' + path.read_text()[-6000:])
        raise
    finally:
        for proc in reversed(processes):
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait(timeout=3)
        for stream in streams:
            stream.close()
