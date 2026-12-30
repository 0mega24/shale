#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Workspaces and the focus on several monitors, which go and come back, and with new lines in init.lua. The words of a row
are those of commands.py."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from commands import AB, ABC, HERE, LINES, SIDE, THERE, check  # noqa: E402

FIRST, SECOND = 'ipc monitor -f HEADLESS-1', 'ipc monitor -f HEADLESS-2'
OFF, ON = 'monitors SIGHUP 1', 'monitors SIGUSR2 2'

PLACES = [
    ('a line takes the name that a command gave', 'ipc monitor HEADLESS-2 -n desk; lines home:1 a:desk b:desk; by_monitor home a,b; '
     'ipc monitor -f desk; focused subspace a'),
    ('a name has 63 bytes at most', f'ipc monitor HEADLESS-2 -n {"m" * 63}; ipc monitor -f {"m" * 63}; focused monitor {"m" * 63}; '
     f'refused too_long monitor HEADLESS-2 -n {"m" * 64}; focused monitor {"m" * 63}; ipc monitor {"m" * 63} -n desk; '
     f'refused no_such_monitor monitor -f {"m" * 63}; focused monitor desk; ipc monitor desk -n HEADLESS-2; {THERE}'),
    ('a monitor by its identity', 'ipc monitor -f unknown:unknown:HEADLESS-2; focused monitor HEADLESS-2; '
     f'ipc monitor -f unknown:unknown:HEADLESS-1; {HERE}; refused no_such_monitor query -m nope:nope:nope -T; '
     'lines home:1 a:unknown:unknown:HEADLESS-2 b:nope:nope:nope,2; by_monitor home a,b'),
    ('another size and scale, and the window goes along', 'open a; ipc monitor --mode 640x480; box a 0 0 640 480; ipc monitor --mode 1280x720; '
     'box a 0 0 1280 720; refused from_0.5_to_8.0 monitor --scale 0.25; ipc monitor --scale 1.5; box a 0 0 853 480'),
    ('the order is that of the places, also after a replug', 'ipc monitor HEADLESS-1 --position 1280,0; ipc monitor HEADLESS-2 --position 0,0; '
     f'ipc subspace -f ^1/^1; {THERE}; ipc subspace -f ^2/^1; {HERE}; {OFF}; {ON}; monitor HEADLESS-2 box 2560,0,1280,720; '
     f'ipc subspace -f ^1/^1; {HERE}; ipc subspace -f ^2/^1; {THERE}'),
    ('the monitor in a direction, also with a panel between', f'start bar; {SECOND}; tell bar layer bar top 32; '
     f'ipc monitor -f west; {HERE}; refused no_such_monitor monitor -f west; refused no_such_monitor monitor -f south; '
     f'ipc monitor -f east; {THERE}; ipc monitor HEADLESS-1 --position 0,0; ipc monitor HEADLESS-2 --position 100,720; ipc monitor -f north; {HERE}; ipc monitor -f south; {THERE}; '
     f'refused no_such_monitor monitor -f east; {OFF}; refused no_such_monitor monitor -f south'),
    ('one with no place of its own makes room', 'ipc monitor HEADLESS-2 --position 222,111; monitor HEADLESS-2 box 222,111,1280,720; '
     'monitor HEADLESS-1 box 1502,111,1280,720'),
    ('on again, with a change', 'ipc monitor HEADLESS-2 --enabled false; by_monitor home,far; ipc monitor HEADLESS-2 --enabled true --transform 180; '
     'monitor HEADLESS-2 transform 180; by_monitor home,far side'),
    ('swap', f'open a; ipc subspace -s side; by_monitor home,far side; at a 2/side; ipc subspace home -s side; at a 1/home; '
     'ipc subspace ^2/side -s ^1/home; at a 2/side; ipc subspace ^1/home -s ^2/side; at a 1/home; by_monitor home,far side'),
    ('a rule sends a window to the next monitor', f'ipc rule -a a monitor=next; open a; at a 2/side; {HERE}; focus -; '
     f'ipc rule -a b monitor=next go_to_window=on; open b; at b 2/side; {THERE}; focus b'),
    ('a preselection stays for the next window here', 'open a; node -p east; ipc rule -a b workspace=side; open b; at b 2/side; tree a|.'),
    ('a bar has its space, but not from a fullscreen window', 'open a; start bar; tell bar layer bar top 32; box a 0 32 1280 688; '
     f'node a -t fullscreen; box a 0 0 1280 720; node a -t tiled; box a 0 32 1280 688; {SECOND}; tell bar layer beside top 40; open b; '
     'box b 1280 40 1280 680; box a 0 32 1280 688; tell bar close bar; box a 0 0 1280 720; box b 1280 40 1280 680'),
    ('a change shows at once on a monitor without the focus', f'{AB}; node a -w side; node b -w side; {HERE}; box a 1280 0 640 720; '
     'ipc config outer_gap 40; box a 1320 40 600 640; ipc config outer_gap 0; box a 1280 0 640 720; '
     'ipc subspace side -l monocle; box a 1280 0 1280 720; ipc subspace side -l tree; box a 1280 0 640 720; node a -r 0.3; box a 1280 0 384 720; '
     'node a -t floating; node a -t tiled; at a 2/side; box a 1280 0 384 720'),
]

FOCUS = [
    # The window that closes was the last of the second list; the first one floats.
    *[(f'{order[-1]} closes, {floats or "none"} floats', f'{ABC}; ' + ''.join(f'node {name} -t floating; ' for name in floats) +
       ''.join(f'node {name} -f; ' for name in order) + f'node {order[-1]} -c; gone {order[-1]}; focus {want}')
      for floats, order, want in (('', 'ca', 'c'), ('b', 'ab', 'a'), ('b', 'cb', 'c'), ('b', 'ba', 'b'), ('b', 'ca', 'c'),
                                  ('b', 'bca', 'c'), ('bc', 'abc', 'b'))],
    ('the last tiled one closes', f'{AB}; node b -t floating; node a -f; node a -c; gone a; focus b'),
    ('a floating, a tiled and a fullscreen one close', f'{ABC}; node b -t floating; node c -t fullscreen; node b -f; focus b; node b -c; gone b; '
     'focus c; node a -c; gone a; node c -c; gone c; tree -'),
    # The windows of a subspace have had the focus in the order b, a, c, and d elsewhere after them.
    *[(f'the order of the focus goes along: {what}', 'lines other:1 moves:2,any rest:2,any; ipc subspace -f moves; '
       f'{ABC}; ipc subspace -f other; open d; node b -t floating; node b -f; node a -f; node c -f; node d -f; {move}; ipc subspace -f {to}; '
       'focus c; node c -c; gone c; focus a; node a -c; gone a; focus b')
      for what, move, to in (('a new line', 'lines other:1 moves:1,any rest:2,any', 'moves'), ('a swap', 'ipc subspace moves -s other', 'other'),
                             ('an unplug', OFF, 'moves'), ('a replug', f'{OFF}; {ON}', 'moves'))],
    ('one closes on the other monitor', f'open a; {SECOND}; open b; open c; node a -f; node c -c; gone c; focus a; {HERE}; {SECOND}; focus b'),
    ('a monitor gives the focus to its window', f'open a; {SECOND}; focus -; {THERE}; {FIRST}; focus a; {HERE}; '
     f'ipc rule -a f monitor=HEADLESS-2 state=floating; open f; focus a; {SECOND}; focus f; {FIRST}; focus a; {SECOND}; open t; {FIRST}; '
     f'focus a; {SECOND}; focus t; node f -f; {FIRST}; focus a; {SECOND}; focus f'),
    ('an open overview does not keep the keyboard', f'open a; ipc overview open; {SECOND}; {THERE}; focus -; {FIRST}; focus a; '
     f'node a -m HEADLESS-2; {HERE}; focus -; ipc overview close; {HERE}; focus -; {SECOND}; focus a'),
    ('its workspace is hidden', 'lines side:2 home:1 far:1; open a; ipc subspace home -s far; focus -; ipc subspace far -s home; '
     'focus a; lines side:2 home:2 far:1; focus -'),
]

GONE = [
    ('without a monitor a window opens and waits for the keyboard', f'open a; {OFF}; ipc subspace -f far; monitors SIGHUP 0; lines home:any; '
     'open d; focus -; monitors SIGUSR2 1; at a 1/home; at d 1/home; focus d; node d -c; gone d; focus a'),
    ('another monitor comes than the one that went last', f'lines home:1+2,any; {SECOND}; open a; ipc monitor HEADLESS-1 --enabled false; '
     'monitors SIGHUP 0; focus -; ipc monitor HEADLESS-1 --enabled true; at a 1/home; focus a; ' + f'{ON}; at a 2/home'),
    ('the next, the previous and the last workspace on all monitors', 'lines b:1+2 a:1+2 only:2 gone:9; ipc workspace -f b; shows b b; '
     f'ipc workspace -f next; shows a a; {HERE}; ipc workspace -f next; shows a only; {THERE}; ipc workspace -f next; shows b b; {THERE}; '
     'ipc workspace -f prev; shows b only; ipc workspace -f prev; shows a a; ipc workspace -f last; shows a only; ipc workspace -f last; shows a a; '
     f'{FIRST}; ipc workspace -a next; shows a only; {HERE}; lines b:1+2; refused there_is_no_next_workspace workspace -f next; '
     'refused there_is_no_last_workspace workspace -f last; refused requires_a_workspace_NAME,_next workspace -f'),
    ('all windows of a workspace close or are minimized', 'lines work:1+2 home:1; ipc workspace -f work; open a; open b; node b -t floating; open keep; '
     f'node keep -g protected; {SECOND}; open c; open stay; node stay -g sticky; {FIRST}; ipc workspace -f home; open h; '
     'ipc workspace --minimize work; node a -f; focus a; node c -f; focus c; ipc workspace --minimize; focus stay; '
     'ipc workspace --close work; gone a; gone b; gone c; refused is_protected_and_stays workspace --close work; '
     'refused is_protected_and_stays workspace --minimize work; node keep -f; focus keep; ipc workspace -f home; ipc workspace --close; gone h; '
     'refused has_no_window_to_close workspace --close; refused no_such_workspace workspace --close nope'),
    ('a workspace shows on all its monitors, and waits', 'lines first:1 side:2 both:1+2 lost:9 free:any; shows first side; ipc workspace -a both; '
     f'shows both both; by_monitor first,both side,both; refused no_such_workspace workspace -a none; {OFF}; by_monitor first,both'),
]

# s is on s2, a on 2 or 1, and f floats on 3
SIDES, ONE = 's1:2,any s2:2,any', 'lines 1:1 3:1'
THREE = f'lines 1:1 2:1 3:1 {SIDES}; ipc subspace -f s2; open s; ipc subspace -f 2; open a; node a -g marked=on; ipc subspace -f 3; open f; node f -t floating'
STAY = 'shows 3 s2; focus f; at s 2/s2; at a 1/'
DOCK = 'lines 1:1+2,1 2:1+2,1 3:1+2,1 4:1+2,1'
DOCKED = f'{DOCK}; node s -w HEADLESS-2/4; node a -w HEADLESS-1/1; ipc subspace -f HEADLESS-1/3'
RELOAD = [
    ('the same lines, another order and a next choice', f'{THREE}; lines 1:1 2:1 3:1 {SIDES}; by_monitor 1,2,3 s1,s2; {STAY}2; '
     f'lines 3:1,any 2:1,any 1:1,any {SIDES}; by_monitor 3,2,1 s1,s2; {STAY}2'),
    ('one line names another monitor, and back', f'{THREE}; lines 1:1 2:1 3:1 s1:2 s2:1; by_monitor 1,2,3,s2 s1; shows 3 s1; focus f; at s 1/s2; '
     f'is s visible False; lines 1:1 2:1 3:1 {SIDES}; by_monitor 1,2,3 s1,s2; at s 2/s2'),
    ('a workspace goes', f'{THREE}; {ONE} {SIDES}; by_monitor 1,3 s1,s2; flags a marked; node a -w HEADLESS-1/1; {STAY}1'),
    ('while a monitor is away', f'{THREE}; {OFF}; by_monitor 1,2,3,s1,s2; at s 1/s2; focus f; lines 1:1 2:1 3:1 {SIDES}; by_monitor 1,2,3,s1,s2; '
     f'{ON}; by_monitor 1,2,3 s1,s2; {STAY}2; {OFF}; lines 1:1 2:1 3:1 s2:2,any s3:2,any; {ON}; by_monitor 1,2,3 s2,s3; {STAY}2'),
    ('a laptop at a dock', f'{THREE}; {DOCKED}; shows 3 2; {OFF}; by_monitor 1,2,3,4,1,2,3,4; focus f; at s 1/4; at a 1/1; {DOCK}; {ON}; '
     'by_monitor 1,2,3,4 1,2,3,4; shows 3 2; focus f; at s 2/4; at a 1/1'),
    ('its lid is closed, and the dock goes', f'{THREE}; {DOCKED}; ipc subspace -f HEADLESS-2/4; ipc monitor HEADLESS-1 --enabled false; monitors SIGHUP 0; {DOCK}; '
     'monitors SIGUSR2 1; shows 4; focus s; ipc monitor HEADLESS-1 --enabled true; by_monitor 1,2,3,4 1,2,3,4; shows 4 4; focus s; at a 1/1; at f 1/3'),
    # What was shown stays, and when that goes the one before it is there, with its window.
    ('what is shown', 'open a; node a -w far; ipc subspace -f far; lines home:1 far:1 side:2; shows far side; focus a; '
     f'lines home:1 far:1 gone:1 side:2; ipc subspace -f gone; lines home:1 far:1 side:2; shows far side; focus a; node a -t floating; '
     f'lines home:1 far:1 gone:1 side:2; ipc subspace -f gone; {SECOND}; lines home:1 far:1 side:2; shows far side; is a visible True; focus -'),
]


def show(*names):
    return '; '.join(f'ipc subspace -f {name}' for name in names)


def two(first, second):
    return 'lines ' + ' '.join(f'{name}:{monitor},any' for monitor, names in ((1, first), (2, second)) for name in names.split())


# When the shown workspace leaves a monitor, that one shows the one before it. One that was never shown there does not count.
LEAVES = [
    ('the shown workspace leaves, and the next one', f'{two("d1 d2 d3 d4 d5", "s1 s2")}; {show("d4")}; {two("d1 d2 d3 d5", "s1 s2 d4")}; shows d1 s1; '
     f'{show("d5", "d3", "d2")}; {two("d1 d3 d5", "s1 s2 d4 d2")}; shows d3 s1; {two("d1 d5", "s1 s2 d4 d2 d3")}; shows d5 s1'),
    ('one that was shown later, on the other monitor', f'{two("d1 d5", "s1 s2")}; {show("d1", "d5", "s1", "s2", "s1")}; '
     f'{two("d1 s2", "s1 d5")}; shows d1 s1'),
    ('a guest goes home', f'{two("d1 d2", "s1 s2")}; {OFF}; {show("d1", "s1")}; {ON}; shows d1 s1'),
    ('the file drops it', f'{two("d1 d2 d5", "s1 s2")}; {show("s2", "d1", "d5")}; {two("d1 d2", "s1 s2")}; shows d1 s2'),
    ('after a replug', f'{two("d1 d2", "s1 s2 s3")}; {show("s1", "s3")}; {OFF}; {ON}; {two("d1 d2 s3", "s1 s2")}; shows d1 s1'),
    ('an action is for the subspace that it names', 'ipc subspace side --add-spacer; ipc subspace side --add-spacer; tree -; '
     'ipc subspace side -l monocle; ipc subspace -f side; layouts tree monocle; tree .|.; ipc subspace -f home; '
     'ipc subspace side -l next; layouts tree tree; ' + '; '.join(f'refused no_such_subspace subspace none {action}' for action in ('-l monocle', '-s home', '--add-spacer'))),
]

# `workspace -a` keeps the monitor with the focus, and each monitor without a subspace of it as it is.
PARTS = {'both': '13', 'back': '31', 'all': '321', 'other': '2'}


def activate():
    steps, shown = ['ipc workspace -a all', 'open a'], ['all'] * 3
    for monitor in '123':
        for name in ('both', 'back', 'all', 'other', 'back'):
            shown = [name if str(i) in PARTS[name] else was for i, was in enumerate(shown, 1)]
            steps += [f'ipc monitor -f HEADLESS-{monitor}', f'ipc workspace -a {name}', f'focused monitor HEADLESS-{monitor}', f'shows {" ".join(shown)}',
                      f'focus {"a" if shown[int(monitor) - 1] == "all" and monitor == "1" else "-"}']
    return '; '.join(steps + [FIRST, 'ipc workspace -a back', 'open b', 'at b 1/back', HERE, 'focus b'])


THREES = [('a workspace on each of its monitors', activate())]
PRIMARY = [
    ('the primary monitor has the focus at the start', 'focused monitor HEADLESS-3; ' + '; '.join(
        f'ipc monitor -f {to}; focused monitor HEADLESS-{n}' for to, n in (('next', 1), ('next', 2), ('next', 3), ('prev', 2), ('prev', 1), ('prev', 3))))]


if __name__ == '__main__':
    check([(LINES + SIDE, '2', PLACES + FOCUS + GONE + RELOAD + LEAVES),
           ('\n'.join(f'workspace("{name}", {", ".join(f"""{{"HEADLESS-{n}"}}""" for n in parts)})' for name, parts in PARTS.items()) + LINES, '3', THREES),
           ('config("monitor.primary", {"gone", "HEADLESS-3"})\n' + LINES + SIDE, '3', PRIMARY)])
