#!/usr/bin/env python3
"""Render and drag an override-redirect overlay across two of three outputs."""
import json
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import DesktopSession, count_color, wait_until  # noqa: E402
try:
    import PIL  # noqa: F401 -- DesktopSession.capture needs Pillow
except ImportError:
    print('SKIP: Pillow (python-pillow) is not installed')
    raise SystemExit(77)

with DesktopSession(input_first=False, config='' if os.environ.get('SHALE_OVERLAY_MENU') else 'rule("OverlayProbe", {focus=true})\n') as s:
    env = s.env

    def wait(predicate):
        def done():
            assert s.compositor.poll() is None
            return predicate()
        wait_until(done)

    def command(text):
        s.input(text, settle=0)  # each test step waits for its own result

    def green_pixels(label, expected):
        """Capture until the monitor shows `expected` green pixels (a new frame may be pending)."""
        count = []
        def counted():
            image = s.capture(label)
            assert image.size == (3840, 720)
            count[:] = [count_color(image, (0, 255, 0))]
            return count[0] == expected
        wait_until(counted, desc=lambda: '%s green pixels, last count %s, want %s' % (label, count, expected))

    overlay, overlay_log = s.start([env['OVERLAY_CLIENT_BIN']], 'overlay')
    wait(lambda: 'ready' in overlay_log.read_text())
    s.start_input()
    green_pixels('before', 320 * 240)
    if env.get('SHALE_OVERLAY_MENU'):
        # A key sent before the compositor focuses the menu owner is dropped.
        # The override-redirect overlay of the other mode is not a listed window.
        wait(lambda: any(w['focused'] for w in json.loads(
            subprocess.check_output([env['SHALEC_BIN'], 'query', '--windows'], env=env, text=True))))
    # --perf counts each window once, and an X11 menu or overlay is none.
    def query(flag, **options):
        return json.loads(subprocess.check_output([env['SHALEC_BIN'], 'query', flag], env=env, text=True), **options)
    counted = [id for id, _ in dict(query('--perf', object_pairs_hook=list))['windows']]
    assert counted == [str(int(w['id'], 16)) for w in query('--windows')], counted
    command('key 30 1')
    command('key 30 0')
    wait(lambda: 'keyboard verified' in overlay_log.read_text())
    command('move 1230 80 3840 720')
    command('button 1')
    green_pixels('pressed', 320 * 240)
    command('move 1330 160 3840 720')
    command('button 0')
    wait(lambda: 'drag verified' in overlay_log.read_text())
    green_pixels('after', 320 * 240)
    # Wine reuses menu XIDs while Xwayland replaces their wl_surfaces.
    # Teardown may destroy the capture subtree before dissociate runs.
    for attempt in range(1, 13):
        command('key 57 1')
        command('key 57 0')
        wait(lambda: f'remapped {attempt}\n' in overlay_log.read_text())
        green_pixels(f'remapped-{attempt}', 320 * 240)
    command('key 30 1')
    command('key 30 0')
    assert overlay.poll() is None
    print('PASS: 76800 exact green pixels before, during and after real pointer drag; '
          'client-local press/release and motion verified across an output boundary')
