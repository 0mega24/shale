#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A binding that repeats while its key is held (shale-43k.6). The function of the binding counts in shale, so no
command is on its way, and an idle timer of shale is the clock: a repeat of 50 ms comes before it, however late the
machine is (shale-sdvi)."""
import json
import signal
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed  # noqa: E402
from stage import Stage  # noqa: E402
from wire import Wire  # noqa: E402

ESC, F7, F8, F9, F10 = 1, 65, 66, 67, 68
NEVER = 600000
COUNT = 'function() n = (n or 0) + 1; shale.run("config", "window_gap", n) end'
# bindings.repeat_delay_ms and repeat_interval_ms, the options of the binding, and whether it repeats
ROWS = [
    ('the default', 0, 40, '', False),
    ('its own delay and interval', 0, NEVER, 'repeat_delay_ms=50, repeat_interval_ms=50', True),
    ('its own interval, no delay for all', 0, NEVER, 'repeat_interval_ms=50', False),
    ('its own interval, a delay for all', 50, NEVER, 'repeat_interval_ms=50', True),
    ('its own delay, an interval for all', NEVER, 50, 'repeat_delay_ms=50', True),
    ('both for all', 50, 50, '', True),
    ('no delay of its own', 50, 50, 'repeat_delay_ms=0', False),
    ('no repeat', 50, 50, 'repeats=false', False)]
# The key that is held, and the steps that end its repeat. F8 opens a table that has F10. What a command does to a key
# stays after a reload, so F7 and F11 are for the commands.
ENDS = [
    ('the release', F9, ''),
    ('another key opens a table', F9, 'hand: key 66 1; hand: key 66 0'),
    ('Escape in the table', F10, 'hand: key 1 1; hand: key 1 0'),
    ('the binding goes', F7, 'ipc wm --unbind F7'),
    ('the overview', F9, 'ipc overview open'),
    ('the lock', F9, 'hand: lock')]
# A mistake costs the option and not the binding
BAD = ['{repeat_delay_ms=-1}', '{repeat_interval_ms="x"}', '{repeats="no"}', '{["repeat"]=false}',
       '{repeat_dealy_ms=5}', '{repeat_delay_ms=1.5}', '"fast"']

with Stage() as stage:
    stage.named['hand'] = stage.hand
    stage.open('a')  # the overview needs a window
    init = stage.path/'config/shale/init.lua'
    base = init.read_text()  # no animations: a key that comes while the overview closes is for the overview
    wire = Wire(stage)
    wire('bind', 's', 'wl_seat')
    wire('bind', 'idle', 'ext_idle_notifier_v1')

    def load(*binds):
        """A new init.lua, and the count starts again. Returns the errors."""
        init.write_text(base + '\n'.join(binds) + '\n')
        stage.signal(signal.SIGUSR1)
        stage.ipc('config', 'window_gap', '0')  # a reload keeps what the function set
        return len(stage.config_errors())

    def count():
        return int(stage.ipc('config', 'window_gap'))

    def ended(what, most=None):
        """No more come. most: how many there are."""
        before = count()
        wire('idle.get_input_idle_notification', 'clock', '250', 's')
        wire('expect', 'clock.idled')
        wire('clock.destroy')
        assert before == count() == (most or before), f'{what}: {before} times, and then {count()}'

    def repeats(what):
        stage.until(lambda: count() >= 4, lambda: f'{what}: repeats, not {count()}')

    for what, delay, interval, options, wanted in ROWS:
        assert load(f'config("bindings.repeat_delay_ms", {delay})',
                    f'config("bindings.repeat_interval_ms", {interval})', f'bind("F9", {COUNT}, {{{options}}})') == 0, what
        stage.hand('key', str(F9), '1')
        if wanted:
            repeats(what)
        else:
            ended(what, 1)
        stage.hand('key', str(F9), '0')
        ended(f'{what}, after the release')

    for options in BAD:
        assert load(f'bind("F9", {COUNT}, {options})') == 1, f'{options} is not reported'
        stage.key(F9)
        ended(options, 1)

    stage.ipc('wm', '--bind', 'F11', '--repeat-delay', '50', '--repeat-interval', '60', '--', 'true')
    bind, = [b for b in json.loads(stage.ipc('wm', '--binds')) if b['keys'] == 'F11']
    assert (bind['repeat_delay_ms'], bind['repeat_interval_ms']) == (50, 60), bind
    try:
        stage.ipc('wm', '--bind', 'F11', '--repeat-delay', '-1', '--', 'true')
        raise AssertionError('a delay below 0 is not refused')
    except Failed:
        pass

    for what, key, steps in ENDS:
        assert load('config("bindings.repeat_delay_ms", 50)', 'config("bindings.repeat_interval_ms", 50)',
                    'config("bindings.chain_timeout_ms", 600000)',
                    *(f'bind("{chord}", {COUNT})' for chord in ('F7', 'F9', 'F8:F10'))) == 0
        if key == F10:
            stage.key(F8)
        stage.hand('key', str(key), '1')
        repeats(what)
        stage.do(steps or f'hand: key {key} 0')
        ended(what)
        if steps:
            stage.hand('key', str(key), '0')
        stage.key(ESC)  # out of the table
        stage.ipc('overview', 'close')
        stage.still()  # until its last frame it takes the keys
