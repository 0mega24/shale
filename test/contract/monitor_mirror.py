#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A mirror leaves the layout and shows its source; it is never the primary monitor, and it stays one through a lock.
A monitor that is placed over another one mirrors that part. When it is a monitor again, or its source is
unplugged, each name, subspace and window is where it was. The pictures of a mirror are in zoom.py and private.py."""
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed  # noqa: E402
from stage import Stage  # noqa: E402

LEFT, RIGHT = (f'monitor("unknown:unknown:HEADLESS-{i}", {{name = "%s"%s}}) ' for i in (1, 2))
NAMES = LEFT % ('left', '') + RIGHT % ('right', '')
SPACES = NAMES + 'workspace("own", {"HEADLESS-2", "any"}) workspace("guest", {"HEADLESS-1", "any"})'
AWAY = (('--position 100,50', '--position 1280,0'), ('--enabled false', '--enabled true'))


def comes_back():
    """Its name finds a monitor that is a mirror or off, and it has its name, subspaces and windows again."""
    for monitors in ('"HEADLESS-2", "any"', '"HEADLESS-2"', '"HEADLESS-2", "HEADLESS-1"'):
        yield (f'subspaces for {monitors}', f'reload {LEFT % ("left", "")}{RIGHT % ("file", "")}workspace("base", {{"HEADLESS-1"}}) '
               f'workspace("one", {{{monitors}}}) workspace("two", {{{monitors}}})', None)
        for name in ('file', 'given'):
            for away, back in AWAY:
                yield (f'{name} after {away}, with {monitors}', f'ipc monitor HEADLESS-2 -n {name}; node a -w {name}/two; '
                       f'ipc monitor {name} {away}; gone; ipc monitor {name} {back}', f'*left@0,0 {name}@1280,0, a on {name}: one >two')


# The steps, then each monitor (* the primary one, = a mirror, ~ of a part) and the subspaces beside the window.
ROWS = [
    ('at the start', '', '*left@0,0 right@1280,0'),
    ('the primary one becomes a mirror', 'ipc monitor right --primary; ipc monitor right --mirror left; draws; one_output', '*left@0,0 HEADLESS-2=left'),
    ('a lock, and nothing changes behind it', 'count; hand: lock; draws; rests; hand: unlock', '*left@0,0 HEADLESS-2=left'),
    ('again, and it has a mirror itself', 'ipc monitor HEADLESS-2 --mirror left; refused left --mirror HEADLESS-2; draws', '*left@0,0 HEADLESS-2=left'),
    ('a monitor again', 'ipc monitor right --mirror off', 'left@0,0 *right@1280,0'),
    ('a mirror since the lock', 'forget; hand: lock; heard hand locked; ipc monitor right --mirror left; hand: unlock; draws', '*left@0,0 HEADLESS-2=left'),
    ('and a monitor under the lock', 'forget; hand: lock; heard hand locked; ipc monitor HEADLESS-2 --mirror off; hand: unlock', 'left@0,0 *right@1280,0'),
    ('by the setting', 'ipc monitor left --primary; config mirror.HEADLESS-2 primary', '*left@0,0 HEADLESS-2=left'),
    ('it follows another choice of the primary one', 'monitors SIGUSR2 3; ipc monitor HEADLESS-3 --primary',
     'left@0,0 HEADLESS-2=HEADLESS-3 *HEADLESS-3@1280,0'),
    ('a mirror of a mirror shows its source', 'ipc monitor left --mirror HEADLESS-2; refused HEADLESS-3 --mirror HEADLESS-1',
     'HEADLESS-1=HEADLESS-3 HEADLESS-2=HEADLESS-3 *HEADLESS-3@0,0'),
    ('it shows its own again', 'ipc monitor HEADLESS-1 --mirror off; ipc monitor HEADLESS-3 --position 1280,0; ipc monitor left --position 0,0', 'left@0,0 HEADLESS-2=HEADLESS-3 *HEADLESS-3@1280,0'),
    ('that one is off', 'ipc monitor HEADLESS-3 --enabled false', '*left@0,0 HEADLESS-2=left'),
    ('and on', 'ipc monitor HEADLESS-3 --enabled true', 'left@0,0 HEADLESS-2=HEADLESS-3 *HEADLESS-3@1280,0'),
    ('and unplugged', 'monitors SIGHUP 2', '*left@0,0 HEADLESS-2=left'),
    ('without it', 'config mirror.HEADLESS-2', '*left@0,0 right@1280,0'),
    ('by the file', f'reload {NAMES}config("mirror.HEADLESS-2", "HEADLESS-1")', '*left@0,0 HEADLESS-2=left'),
    ('not in the file any more', f'reload {NAMES}', '*left@0,0 right@1280,0'),
    ('over the other one', 'ipc monitor left --position 0,0; ipc monitor right --position 100,50; draws', '*left@0,0 HEADLESS-2~left@100,50'),
    # Rounding can put the part a hair beside the picture, where wlroots would stop
    ('over a turned one', 'ipc monitor right --position 1280,0 --scale 2; ipc monitor left --position 0,0 --scale 1.75 --transform 180; ipc monitor right --position 201,50; draws; '
     'ipc monitor right --position 1280,0 --scale 1; ipc monitor left --position 0,0 --scale 1 --transform normal', '*left@0,0 right@1280,0'),
    ('beside it', 'ipc monitor right --position 1280,0', '*left@0,0 right@1280,0'),
    ('of itself', 'refused left --mirror left', '*left@0,0 right@1280,0'),
    # Its settings do not make it a monitor again: that one would show the picture of the other
    ('a mirror with other settings', 'ipc monitor right --mirror left; ipc monitor HEADLESS-2 --mode 800x600 --scale 2 --position 3000,0; draws; '
     'ipc monitor HEADLESS-2 --mode 1280x720 --scale 1 --enabled true; draws', '*left@0,0 HEADLESS-2=left'),
    ('the source is off, and one monitor stays', 'ipc monitor left --enabled false; refused HEADLESS-2 --enabled false', '*right@0,0'),
    ('a mirror that is off is no mirror', 'ipc monitor left --enabled true; ipc monitor left --position 0,0; ipc monitor right --mirror left; '
     'ipc monitor HEADLESS-2 --enabled false; refused left --enabled false', '*left@0,0'),
    ('and a monitor when it is on', 'ipc monitor HEADLESS-2 --enabled true; ipc monitor right --position 1280,0', '*left@0,0 right@1280,0'),
    ('the source by the setting is off', 'config mirror.HEADLESS-2 HEADLESS-1; ipc monitor left --enabled false', '*right@0,0'),
    ('and on', 'ipc monitor left --enabled true', '*left@0,0 HEADLESS-2=left'),
    ('without the setting', 'config mirror.HEADLESS-2; ipc monitor left --position 0,0; ipc monitor right --position 1280,0', '*left@0,0 right@1280,0'),
    # The source shows a subspace of its mirror and goes. The mirror takes that subspace back, and the
    # source shows its own again, with a window that was never on it: that window does not enter the source.
    ('a window that was never on right', f'reload {SPACES} workspace("other", {{"HEADLESS-2"}}); a: open a; node a -w guest; ipc subspace -f other',
     '*left@0,0 right@1280,0, a on left: >guest'),
    ('the source goes', f'node a -w own; ipc monitor left --mirror right; ipc subspace -f guest; reload {SPACES}; monitors SIGHUP 1',
     '*left@0,0, a on left: guest >own'),
    ('and is back', 'monitors SIGUSR2 2; ipc monitor left --position 0,0', None),
    *comes_back(),
    ('a reload names a mirror', f'ipc monitor HEADLESS-2 {AWAY[0][0]}; reload {LEFT % ("left", "")}{RIGHT % ("file2", "")}; ipc monitor file2 --position 1280,0',
     '*left@0,0 file2@1280,0, a on left: >2'),
    ('a reload turns it on', f'ipc monitor HEADLESS-2 --enabled false; reload {LEFT % ("left", "")}{RIGHT % ("file", ", enabled = true")}; '
     'ipc monitor file --position 1280,0', '*left@0,0 file@1280,0, a on left: >2'),
    ('the other one took its name', 'ipc monitor HEADLESS-2 -n given; ipc monitor given --position 100,50; ipc monitor HEADLESS-1 -n given; '
     'ipc monitor given --position 0,0', '*given@0,0 HEADLESS-2~given@100,50, a on given: >2'),
    ('so it has the one of the file', 'ipc monitor HEADLESS-2 --position 1280,0', '*given@0,0 file@1280,0, a on given: >2'),
]


class Mirror(Stage):
    frames = 0

    def all(self):
        return self.query('--perf')['monitors']

    def draws(self):
        """The mirror draws a new frame of its source."""
        def drawn():
            mirror = self.all()['HEADLESS-2']
            return mirror['mirror_showing'] and mirror['mirror_frames'] > self.frames
        self.until(drawn, self.all)
        self.frames = 0

    def count(self):
        self.frames = self.all()['HEADLESS-2']['mirror_frames']

    def rests(self):
        """It draws no more: nothing tells that, so it gets time to do it."""
        def still():
            before = self.all()['HEADLESS-2']['mirror_frames']
            time.sleep(.2)
            return self.all()['HEADLESS-2']['mirror_frames'] == before
        self.until(still, self.all)

    def one_output(self):
        """No client may get a mirror as an output: wlroots stops when one is not in the layout."""
        assert self.capture()[:2] == (1280, 720)

    def config(self, key, value=''):
        self.ipc('config', key, value)

    def reload(self, *text):
        (self.path/'config/shale/init.lua').write_text(STILL + ' '.join(text))
        self.signal(signal.SIGUSR1)

    def gone(self):
        assert all(m['connector'] != 'HEADLESS-2' or not m['in_use'] for m in self.state().monitors.values()), self.stream.monitors

    def refused(self, *args):
        try:
            self.ipc('monitor', *args)
        except Failed:
            return
        raise AssertionError(f'{args} is no error')

    def says(self):
        state = self.state()
        found = {m['connector']: m for m in state.monitors.values()}
        text = []
        for connector, output in sorted(self.all().items()):
            monitor, source = found.get(connector), output.get('mirror_of')
            if source:
                part = output['mirror_region']
                text.append(connector + ('~' if part else '=') + found[source]['name'] + ('@{x},{y}'.format(**part) if part else ''))
                assert not monitor or not monitor['in_use'] and monitor['mirror_of'] == found[source]['id'], (monitor, output)
            elif monitor and monitor['in_use']:
                text.append('*' * monitor['primary'] + monitor['name'] + '@{x},{y}'.format(**monitor['box']))
                assert monitor['mirror_of'] is None, monitor
        text = ' '.join(text)
        for window in state.windows.values():
            spaces = sorted((s for s in state.subspaces.values() if s['monitor'] == window['monitor']), key=lambda s: s['order'])
            text += f', a on {state.monitors[str(window["monitor"])]["name"]}: ' + ' '.join(
                '>' * (s['id'] == window['subspace']) + s['name'] for s in spaces)
        return text


STILL = 'config{["animation.profile"] = "none", border_width = 0, outer_gap = 0}\n'
with Mirror(NAMES) as stage:
    stage.named['hand'] = stage.hand
    stage.start('a')
    for what, steps, want in ROWS:
        stage.do(steps)
        got = stage.says()
        assert want in (None, got), f'{what}:\n  got  {got}\n  want {want}'
