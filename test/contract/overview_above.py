#!/usr/bin/env python3
"""A layer surface with the rule above_overview is above the open Overview and under the lock, and gets no input from
either. Every other layer surface stays under the Overview."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from stage import Stage  # noqa: E402

BAR, LOCK, BLACK = '808080', '404040', '000000'
HIGH = 100
CONFIG = '''config("overview.dim_color", "#000000FF")
rule("titles*", {above_overview = true})
'''
ENTER = 28
HOME = (2500, 700)  # on the second monitor, under the bars


def see(stage, what, *want):
    """The color of each bar of the second monitor, which has no card, from the top."""
    def got():
        return tuple(stage.look('HEADLESS-2', 300, i * HIGH + 10, 600, HIGH - 20) for i in range(len(want)))
    stage.until(lambda: got() == want, lambda: f'{what}: {got()}, not {want}')


def main():
    with Stage(CONFIG) as stage:
        stage.move(*HOME)
        stage.ipc('monitor', 'HEADLESS-1', '-f')
        stage.open('a')
        stage.open('b')
        stage.ipc('monitor', 'HEADLESS-2', '-f')
        bars = stage.start('bars')
        bars('layer', 'bar', 'overlay', str(HIGH))
        bars('layer', 'titles', 'top', str(HIGH))
        see(stage, 'closed', BAR, BAR)
        stage.ipc('overview', 'open')
        see(stage, 'open', BLACK, BAR)
        bars('layer', 'late', 'overlay', str(HIGH))
        bars('layer', 'titles_late', 'top', str(HIGH))
        # From the top now: late, bar, titles_late, titles.
        see(stage, 'mapped while it is open', BLACK, BLACK, BAR, BAR)
        bars('draw', 'titles')
        bars('draw', 'bar')
        see(stage, 'after a new picture', BLACK, BLACK, BAR, BAR)
        for keyboard in ('exclusive', 'none'):
            bars('layer', 'titles_late', 'top', str(HIGH), keyboard)
            bars('draw', 'titles_late')
            see(stage, f'keyboard {keyboard}', BLACK, BLACK, BAR, BAR)
        stage.ipc('rule', '-r', 'all')
        see(stage, 'no rule', BLACK, BLACK, BLACK, BLACK)
        stage.ipc('rule', '-a', 'titles', 'above_overview=on')
        see(stage, 'the rule again', BLACK, BLACK, BLACK, BAR)

        # Over the cards of the first monitor, and it takes input everywhere.
        stage.ipc('monitor', 'HEADLESS-1', '-f')
        stage.ipc('rule', '-a', 'cover', 'above_overview=on')
        cover = stage.start('cover', 'pointer')
        cover('layer', 'cover', 'overlay', '0')
        stage.until(lambda: stage.look('HEADLESS-1', 0, 0, 1280, 720) == BAR, 'the cover to be above the cards')
        stage.forget()
        stage.ipc('node', stage.windows()['b']['id'], '-f')
        for name, x in (('a', 320), ('b', 960)):
            stage.ipc('overview', 'open')
            stage.move(x, 360)
            stage.press()
            stage.release()
            stage.until(lambda name=name: stage.focused() == name, f'the click on the card of {name}')
            stage.move(*HOME)
            stage.settle()
            assert not any(event.startswith('press') for event in cover.events), cover.events
            stage.forget()
        stage.ipc('overview', 'open')
        stage.move(320, 360)
        stage.move(330, 360)
        stage.expect('a motion while the Overview is open')
        stage.key(ENTER)
        stage.until(lambda: stage.focused() == 'a', 'Enter on the card under the pointer')
        stage.move(*HOME)

        stage.ipc('overview', 'open')
        locker = stage.client()
        locker('lock')
        stage.wait(lambda: locker.take('locked'), 'the lock')
        see(stage, 'locked', LOCK, LOCK, LOCK, LOCK)
        stage.until(lambda: stage.look('HEADLESS-1', 0, 0, 1280, 720) == LOCK, 'the lock to be above the cover')
        locker.kill()
        see(stage, 'the lock client died', BLACK, BLACK, BLACK, BLACK)
        assert stage.look('HEADLESS-1', 0, 0, 1280, 720) == BLACK


main()
