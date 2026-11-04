#!/usr/bin/env python3
"""Optional installed-Flameshot integration; requires grim, Qt/XCB and PIL."""
import json
import os
from pathlib import Path
import re
import subprocess
import time

try:
    from PIL import Image, ImageChops
except ImportError:
    print('SKIP: Pillow (python-pillow) is not installed')
    raise SystemExit(77)
from desktop_session import DesktopSession

root = Path(__file__).resolve().parents[1]
config = '''
rule("flameshot", {focus=true})
rule("NativeCapture", {state="floating", border=false, corner_radius=0, blur=false})
rule("*", {blur=true})
rule("DesktopPattern", {state="floating", border=false, corner_radius=0})
config("blur.enabled", true)
config("corner.radius", 12)
'''
with DesktopSession(config, directory=os.environ.get('SHALE_CAPTURE_DEBUG')) as s:
    config_path = s.path / 'config/flameshot/flameshot.ini'
    config_path.parent.mkdir(parents=True)
    config_path.write_text('[General]\nuseGrimAdapter=true\nshowStartupLaunchMessage=false\n'
                           'showDesktopNotification=false\n')
    _, log = s.start([str(root / 'build/test/x11_pattern_client'), str(s.path / 'pattern-go')], 'pattern')
    s.wait(lambda: 'DesktopPattern' in s.ipc('query', '--windows'))
    (s.path / 'pattern-go').touch()
    s.wait(lambda: 'pattern-ready' in log.read_text())
    _, native_log = s.start([str(root / 'build/test/headless_client')], 'native',
                            extra={'SHALE_HEADLESS_APP_ID': 'NativeCapture'})
    s.wait(lambda: 'mapped' in native_log.read_text() and 'NativeCapture' in s.ipc('query', '--windows'))
    native = next(w for w in json.loads(s.ipc('query', '--windows')) if w['app_id'] == 'NativeCapture')
    s.ipc('node', native['id'], '-v', str(2600 - native['rectangle']['x']),
          str(150 - native['rectangle']['y']))
    time.sleep(.6)
    before = s.capture('desktop')

    def overlay_present():
        result = subprocess.run(['xdotool', 'search', '--onlyvisible', '--class', 'flameshot'],
                                env=s.env, capture_output=True, text=True)
        return bool(result.stdout.strip())

    def launch(target, label):
        _, log = s.start([str(root / 'contrib/shale-flameshot'), 'gui', '--path', str(target),
                          '--accept-on-select', '--print-geometry'], label,
                         extra={'XDG_CURRENT_DESKTOP': 'shale', 'XDG_SESSION_TYPE': 'wayland'})
        s.wait(overlay_present, timeout=30)
        time.sleep(.5)
        return log

    # Continuous drags cross each output boundary, then both together. Qt's
    # selection widget consumes its first motion to initialize the anchor.
    for index, (left, right) in enumerate([(100, 1400), (2500, 2800), (100, 2800)]):
        s.ipc('node', '-f', native['id'])
        time.sleep(.5)
        before = s.capture(f'desktop-{index}')
        target = s.path / f'flameshot-region-{index}.png'
        log = launch(target, f'flameshot-{index}')
        s.input(f'move {left} 100 3840 720')
        s.input('button 1')
        s.input(f'move {left + 20} 120 3840 720')
        s.input(f'move {(left + right) // 2} 200 3840 720')
        s.input(f'move {right} 300 3840 720')
        s.capture(f'flameshot-drag-{index}')
        s.input('button 0')
        s.wait(lambda: target.exists(), timeout=20)
        s.wait(lambda: re.search(r'\d+x\d+\+\d+\+\d+', log.read_text()))
        geometry = re.search(r'(\d+)x(\d+)\+(\d+)\+(\d+)', log.read_text())
        width, height, x, y = map(int, geometry.groups())
        assert (width, height) == (right - left, 200), geometry.group()
        # Flameshot's inclusive QRect normalization chooses anchor+1 when
        # dragging down/right. Compare the exact client-reported selection.
        assert abs(x - left) <= 1 and abs(y - 100) <= 1, geometry.group()
        with Image.open(target) as result:
            assert result.size == (width, height)
            assert ImageChops.difference(result.convert('RGB'),
                                        before.crop((x, y, x + width, y + height))).getbbox() is None
        s.wait(lambda: not overlay_present())
        print('PASS: actual Flameshot drag and exact desktop pixels', geometry.group())

    cancelled = s.path / 'cancelled.png'
    launch(cancelled, 'flameshot-cancel')
    s.input('key 1 1')
    s.input('key 1 0')
    s.wait(lambda: not overlay_present())
    assert not cancelled.exists()
    print('PASS: Flameshot Escape cancellation; all three outputs; native Wayland content included')
