#!/usr/bin/env python3
"""A half-transparent color of the config, over a window or over black, gives the mix of both and never flares: a scene
takes premultiplied colors, and a blurred shadow a straight one. The same in the middle of the fade of the Overview."""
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
     'ipc config shadow.enabled true; ipc config shadow.color #80808080; ipc config shadow.offset_x 40; '
     'ipc config shadow.blur_sigma 0; node a -v -300 0', SHADOW, HALF),
    ('a soft one', 'ipc config shadow.blur_sigma 4; node a -v 1 0', SHADOW, HALF),
    ('that of a faint window', 'ipc config opacity.default 0.5; node a -v 1 0', SHADOW, '202020'),
]


def main():
    with Stage(CONFIG) as stage:
        wrong = []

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

        # Window, mark and backdrop have one color here, so no moment of the fade is lighter.
        stage.do('ipc config shadow.enabled false; ipc config opacity.default 1; node a -t tiled; '
                 'ipc config overview.selection_color #808080FF; ipc config overview.dim_color #80808080; ipc overview open')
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
