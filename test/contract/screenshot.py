#!/usr/bin/env python3
"""Actual slurp/grim selection pixels and cancellation in an isolated desktop."""
from pathlib import Path
import os
import re
try:
    from PIL import Image, ImageChops
except ImportError:
    print('SKIP: Pillow (python-pillow) is not installed')
    raise SystemExit(77)
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import DesktopSession  # noqa: E402

config = '''
config("corner.radius", 12)
config("blur.enabled", true)
config("blur.strength", 10)
profile("selection", {open={duration_ms=0}, close={duration_ms=0}})
config("animation.layer.selection", "selection")
rule("selection", {blur=false})
rule("*", {blur=true})
rule("DesktopPattern", {state="floating", border=false, corner=0})
'''
def settled(session, name, shows):
    """The first capture that shows what the test waits for and is equal to the one before it."""
    captures = [None]
    def same_twice():
        captures.append(session.capture(name))
        return captures[-2] is not None and shows(captures[-1]) and captures[-2].tobytes() == captures[-1].tobytes()
    session.wait(same_twice)
    return captures[-1]


with DesktopSession(config, directory=os.environ.get("SHALE_CAPTURE_DEBUG")) as session:
    root = Path(__file__).resolve().parents[2]
    _, log = session.start([os.environ.get('PATTERN_CLIENT_BIN', str(root/'build/test/x11_pattern_client')), str(session.path/'pattern-go')], 'pattern')
    session.wait(lambda: any('DesktopPattern' in w['app_id'] for w in session.state().listed()))
    (session.path/'pattern-go').touch()
    session.wait(lambda: 'pattern-ready' in log.read_text())
    session.input('move 3000 600 3840 720')  # else the cursor shows on the pattern
    # Exclude slurp's selection border; the selected desktop must remain sharp.
    box = (140,140,220,180)
    before = settled(session, 'desktop', lambda image: len(image.crop(box).getcolors(80*40)) > 1)
    print('pattern windows', session.state().listed())
    assert before.size == (3840, 720)
    env = {'HOME':str(session.path/'home'), 'WAYLAND_DEBUG':'client'}
    process, log = session.start([str(root/'test/support/shale-screenshot')], 'selection', extra=env)
    session.wait(lambda: 'ack_configure' in log.read_text() and '"selection"' in log.read_text())
    session.wait(lambda: session.capture('overlay').getpixel((150,150)) != before.getpixel((150,150)))
    session.input('move 100 100 3840 720')
    session.input('button 1')
    session.input('move 350 280 3840 720')
    # slurp draws its black border together with the selection.
    selected = settled(session, 'selection-active', lambda image: image.getpixel((225,100)) == (0,0,0))
    assert ImageChops.difference(selected.crop(box), before.crop(box)).getbbox() is None, ('selection overlay changed pixels', before.getpixel((150,150)), selected.getpixel((150,150)), before.getpixel((154,150)), selected.getpixel((154,150)))
    session.input('button 0')
    session.wait(lambda: process.poll() is not None)
    assert process.returncode == 0, log.read_text()[-1500:]
    directory = session.path/'home/Pictures/Screenshots'
    files = list(directory.glob('*.png'))
    assert len(files)==1, files
    with Image.open(files[0]) as result:
        assert result.size==(251,181), result.size
        # The headless output has no hardware cursor plane, so wlroots paints the software cursor into
        # every output frame, with or without grim -c. Its arrow tip sits on the corner pixel at the
        # release point (350,280). The slurp overlay is gone by now, so a fresh capture at the same
        # pointer position is the exact expected frame; the desktop must differ from `before` only
        # at that tip.
        after = session.capture('after')
        region = (100,100,351,281)
        assert ImageChops.difference(result.convert('RGB'), after.crop(region)).getbbox() is None, 'saved pixels differ from desktop region'
        tip = ImageChops.difference(after.crop(region), before.crop(region)).getbbox()
        assert tip is None or (tip[0] >= 240 and tip[1] >= 170), ('desktop region changed away from the cursor tip', tip)
    process, log = session.start([str(root/'test/support/shale-screenshot')], 'cancel', extra=env)
    # Each output maps a layer surface. Sending Escape before all three
    # configure and keyboard-enter events can lose its press during focus
    # handover and deliver only the release to slurp.
    session.wait(lambda: log.read_text().count('.ack_configure(') >= 3 and
                 re.search(r'wl_keyboard#\d+\.enter', log.read_text()))
    session.input('key 1 1')
    session.input('key 1 0')
    session.wait(lambda: process.poll() is not None)
    assert process.returncode != 0
    assert list(directory.glob('*.png'))==files
    assert not list(directory.glob('.*.png'))
    print('PASS: real slurp pointer drag remains sharp under catch-all blur; grim saved exact 251x181 desktop pixels; Escape leaves no file')
