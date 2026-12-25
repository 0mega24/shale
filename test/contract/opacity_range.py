#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""wlroots aborts on an opacity outside 0 to 1. An animation whose curve overshoots, and one that ends at an opacity
outside, stay within it."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import Stage  # noqa: E402

WINDOW, BLACK = '808080', '000000'
# The curves of the profile "default" overshoot.
CONFIG = '''config{["overview.animation"] = "default", ["overview.dim_color"] = "#000000FF", ["animation.profile"] = "bright"}
animation("bright", {close = {tracks = {"opacity"}, duration_ms = 60, opacity_to = 2}})
workspace("one", {"HEADLESS-1"}) workspace("two", {"HEADLESS-1"})
rule("hidden", {workspace = "two"})
'''


def main():
    with Stage(CONFIG) as stage:
        def corner(color, what):
            stage.until(lambda: stage.look('HEADLESS-1', 0, 0, 16, 16) == color, what)
        stage.move(1900, 600)
        stage.ipc('monitor', 'HEADLESS-1', '-f')
        stage.open('hidden')  # its card fades: a window of a shown subspace only moves
        client = stage.open('a')
        corner(WINDOW, 'the window')
        stage.ipc('overview', 'open')
        corner(BLACK, 'the open Overview')
        stage.ipc('overview', 'close')
        corner(WINDOW, 'the closed Overview')
        client('close', 'a')
        corner(BLACK, 'the end of the window')


main()
