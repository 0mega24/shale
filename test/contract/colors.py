#!/usr/bin/env python3
"""A half-transparent color of the config, over a window or over black, gives the mix of both and never flares: a scene
takes premultiplied colors, and a blurred shadow a straight one. The same in the middle of the fade of the Overview.
And each key of a border, a corner, a shadow and the dimming shows at once on a window that stands still."""
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from desktop_session import capture  # noqa: E402
from stage import Stage  # noqa: E402

GREY, HALF = '808080', '404040'  # a window; the same color, half-transparent, over black
FADE = 500  # ms
CONFIG = f'''config{{["idle.fade_duration_ms"] = 0, ["overview.animation"] = "slow"}}
profile("slow", {{close = {{tracks = {{"opacity"}}, duration_ms = {FADE}}}}})
'''
RIGHT, WINDOW, SHADOW = (900, 300), (100, 300), (676, 300)
# What is set, a place on the monitor, and its color there. There is one window, a, on black.
ROWS = [
    ('a border', 'ipc config border_width 40; ipc config focused_border_color #80808080', (10, 300), HALF),
    ('no border', 'ipc config border_width 0', WINDOW, GREY),
    ('a preselection', 'ipc config presel_feedback_fill_alpha 1; ipc config presel_feedback_color #80808080; node a -p east', RIGHT, HALF),
    ('one that is fainter', 'ipc config presel_feedback_fill_alpha 0.5', RIGHT, '202020'),
    ('a window without the focus', 'node a -p ~east; ipc config dim_inactive.unfocused_color #80808080; '
     'ipc config dim_inactive.default 1; ipc monitor -f HEADLESS-2', WINDOW, GREY),
    ('a sharp shadow beside a window', 'ipc monitor -f HEADLESS-1; node a -t floating; '
     'node a -v -300 0; '
     'ipc config shadow.enabled true; ipc config shadow.color #80808080; ipc config shadow.offset_x 40; '
     'ipc config shadow.blur_sigma 0', SHADOW, HALF),
    ('a soft one', 'ipc config shadow.blur_sigma 4', SHADOW, HALF),
    ('that of a faint window', 'ipc config opacity.default 0.5', SHADOW, '202020'),
]

EDGE, INNER, CORNER, MIDDLE = (324, 300), (350, 300), (328, 188), (636, 300)
BESIDE, BELOW, END = (970, 300), (640, 550), (1000, 300)  # of the shadow at an offset of 40, and where it ends
# A window of 640x360 in the middle stands still: what is set, and a color. A window in the scratchpad hides without
# the focus, so it has only the rows without a step before.
STILL = [
    ('', 'border_width 20', EDGE, '5cc4c4'),
    ('', 'focused_border_color #404040', EDGE, HALF),
    ('', 'corner.radius 40', CORNER, '000000'),
    ('', 'corner.radius 0', CORNER, HALF),
    ('', 'border_width 40', INNER, HALF),
    ('', 'border_width 0', EDGE, GREY),
    ('', 'shadow.blur_sigma 0', BESIDE, '000000'),
    ('', 'shadow.offset_x 40', BESIDE, '000000'),
    ('', 'shadow.color #202020', BESIDE, '000000'),
    ('', 'shadow.enabled true', BESIDE, '202020'),
    ('', 'shadow.color #606060', BESIDE, '606060'),
    ('', 'shadow.offset_y 40', BELOW, '606060'),
    ('', 'shadow.offset_y 0', BELOW, '000000'),
    ('', 'shadow.blur_sigma 4', END, 'mixed'),
    ('', 'shadow.offset_x 0', BESIDE, '000000'),
    ('', 'shadow.offset_y 40', BELOW, '606060'),
    ('', 'shadow.enabled false', BELOW, '000000'),
    ('', 'opacity.default 0.5', MIDDLE, HALF),
    ('', 'opacity.default 1', MIDDLE, GREY),
    ('ipc config border_width 20; ipc monitor -f HEADLESS-2', 'normal_border_color #202020', EDGE, '202020'),
    ('', 'dim_inactive.default 1', MIDDLE, '000000'),
    ('', 'dim_inactive.unfocused_color #606060', MIDDLE, '606060'),
    ('node a -g urgent=on', 'dim_inactive.urgent_color #202020', MIDDLE, '202020'),
    ('ipc config dim_inactive.default 0', 'urgent_border_color #606060', EDGE, '606060'),
    ('ipc monitor -f HEADLESS-1; node a -t tiled; ipc subspace -l monocle', 'borderless_monocle false', (4, 300), HALF),
    ('', 'borderless_monocle true', (4, 300), GREY),
]


def still(scratch):
    """The rows that are wrong."""
    wrong = []
    rows = STILL[:next(i for i, row in enumerate(STILL) if row[0])] if scratch else STILL
    with Stage('rule("a", {state = "floating", size = "640x360", position = "50%,50%"})\n') as stage:
        stage.move(1900, 600)
        stage.ipc('monitor', 'HEADLESS-1', '-f')
        stage.open('a')
        stage.do('ipc scratchpad demote a; ipc scratchpad toggle a' if scratch else '')
        for before, setting, place, want in rows:
            stage.do(before)
            stage.do(f'ipc config {setting}')
            for _ in range(20):
                if (got := stage.look('HEADLESS-1', *place, 8, 8)) == want:
                    break
            else:
                wrong.append(f'{setting}{", in the scratchpad" * scratch}: {got}, not {want}')
    return wrong


def main():
    with Stage(CONFIG) as stage:
        wrong = still(False) + still(True)

        def see(what, place, want):
            for _ in range(20):  # each look is a frame, and the first one can be too early
                if (got := stage.look('HEADLESS-1', *place, 8, 8)) == want:
                    return
            wrong.append(f'{what}: {got}, not {want}')

        stage.move(1900, 600)
        stage.ipc('monitor', 'HEADLESS-1', '-f')
        stage.open('a')
        for what, steps, place, want in ROWS:
            stage.do(steps)
            see(what, place, want)

        # Window, mark and wallpaper have one color here, so no moment of the fade is lighter.
        stage.start('wall')('layer', 'wall', 'background', '0')
        stage.do('ipc config shadow.enabled false; ipc config opacity.default 1; node a -t tiled; '
                 'ipc config overview.selection_color #808080FF; ipc config overview.dim_color #80808080; ipc overview open --mode rows')
        see('the backdrop', (4, 4), GREY)
        stage.ipc('overview', 'close')
        end, lightest = time.monotonic() + FADE / 1000, []
        while time.monotonic() < end:
            lightest.append(max(capture(stage.env, 'HEADLESS-1')[2]))
        if max(lightest) > 0x81:
            wrong.append(f'the lightest color in each picture of the closing Overview: {bytes(lightest).hex(" ")}')

        init = stage.path/'config/shale/init.lua'
        init.write_text(f'{init.read_text()}config("idle.dim_color", "#80808080") idle({{{{timeout_ms = 1, action = "dim"}}}})')
        stage.signal(signal.SIGUSR1)
        see('an idle monitor', WINDOW, GREY)
        assert not wrong, '\n'.join(wrong)


main()
