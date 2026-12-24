#!/usr/bin/env python3
"""Where a window is, on each way that takes it to another subspace. The three monitors are 1280 wide, side by side. One that
goes and returns is on the right of the others. `far` goes to HEADLESS-3 when a window comes to that one.
The words of a row are those of commands.py."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from commands import AB, HERE, LINES, SIDE, THERE, check  # noqa: E402

FLOAT = f'open a; open f; node f -t floating; lies f home 320,144'
GRAB, DROP = 'hand modifiers 64; to f 50 50; press', 'release; hand modifiers 0'
GRAB_TILE = f'{AB}; hand modifiers 64; to b 100 100; press; pointer_by 1000 0; lies b home 640,0'
GRAB_TAB = 'open a pointer drag; tell a open tab; lies tab home 640,0; to a 50 50; press; settle; tell a drag a tab; pointer_by 1500 0; lies tab side 1542,42'
STICKY = f'{FLOAT}; node f -g sticky=on; ipc subspace -f far; lies f far 320,144; focus f'
PLACES = [
    ('the pointer moves a floating window to another monitor and back', f'{FLOAT}; {GRAB}; pointer_by 900 0; lies f side 1220,144; focus f; {THERE}; '
     f'pointer_by -900 0; lies f home 320,144; focus f; {HERE}; pointer_by 900 0; {DROP}; lies f side 1220,144; focus f; {THERE}; on home a'),
    ('to a monitor without a workspace', f'{FLOAT}; {GRAB}; pointer_by 2400 0; lies f far 2720,144; focus f; {DROP}; lies f far 2720,144'),
    ('the pointer makes it so wide that its centre is on another monitor',
     f'{FLOAT}; hand modifiers 64; to f 630 200; press 273; pointer_by 1500 0; lies f side 320,144; focus f; {THERE}; release 273; hand modifiers 0'),
    ('a tile to an empty subspace', f'{GRAB_TILE}; {DROP}; lies b side 1280,0; focus b; {THERE}; lies a home 0,0; tree b'),
    ('a tile beside one on another monitor', f'ipc monitor -f HEADLESS-2; open c; ipc monitor -f HEADLESS-1; {AB}; hand modifiers 64; to b 100 100; '
     f'press; pointer_by 700 200; {DROP}; lies b side 1280,0; lies c side 1920,0; focus b; tree b|c'),
    ('a tile to a monitor without a workspace',
     f'{AB}; hand modifiers 64; to b 100 100; press; pointer_by 2000 0; {DROP}; lies b far 2560,0; focus b; lies a home 0,0'),
    ('its monitor goes while the pointer moves a window', f'{FLOAT}; {GRAB}; pointer_by 900 0; lies f side 1220,144; '
     'ipc monitor HEADLESS-2 --enabled false; lies f side away; focus a; pointer_by 10 0; lies f far 1230,144; ipc monitor HEADLESS-2 --enabled true; '
     f'pointer_by 10 0; {DROP}; lies f far 1240,144; focus a'),
    ('and the user lets go then', f'{FLOAT}; {GRAB}; pointer_by 900 0; ipc monitor HEADLESS-2 --enabled false; {DROP}; lies f side away; focus a; '
     'ipc monitor HEADLESS-2 --enabled true; lies f side 2500,144; focus a'),
    ('the monitor goes where the window was before', f'{FLOAT}; {GRAB}; pointer_by 900 0; ipc monitor HEADLESS-1 --enabled false; lies f side -60,144; '
     f'lies a home away; {DROP}; ipc monitor HEADLESS-1 --enabled true; lies f side -60,144; lies a home 2560,0; focus f'),
    ('a window that waits joins the monitor under the pointer', f'{FLOAT}; {GRAB}; pointer_by 20 0; ipc monitor HEADLESS-1 --enabled false; '
     f'lies f home away; focus -; pointer_by 10 0; lies f side 350,144; {DROP}; focus f; ipc monitor HEADLESS-1 --enabled true; lies f side 350,144'),
    ('also while the pointer changes its size', f'{FLOAT}; hand modifiers 64; to f 630 200; press 273; pointer_by 100 0; lies f home 320,144; '
     'ipc monitor HEADLESS-1 --enabled false; lies f home away; pointer_by 10 0; lies f side 320,144; release 273; hand modifiers 0; focus f; '
     'ipc monitor HEADLESS-1 --enabled true; lies a home 2560,0'),
    ('the monitor goes to which the pointer moves a tile', f'{GRAB_TILE}; ipc monitor HEADLESS-2 --enabled false; lies b home 640,0; {DROP}; '
     'lies b side away; focus a; ipc monitor HEADLESS-2 --enabled true; lies b side 2560,0; focus a'),
    ('the monitor goes from which the pointer moves a tile', f'{GRAB_TILE}; ipc monitor HEADLESS-1 --enabled false; lies b home away; {DROP}; '
     'lies b side 0,0; focus b; ipc monitor HEADLESS-1 --enabled true; lies b side 0,0; lies a home 2560,0'),
    ('a client drags its window, and drops it', f'{GRAB_TAB}; release; lies tab side 1542,42; focus a; lies a home 0,0; is tab state floating'),
    ('it cancels: a tile has its cell again, and floats where it would have before', f'{GRAB_TAB}; tell a drop-source; lies tab home 640,0; release; tree a|tab; on side -; '
     'node tab -t floating; lies tab home 320,144; node tab -v 100 30; node tab -t tiled; to a 50 50; press; settle; tell a drag a tab; pointer_by 1500 0; '
     'lies tab side 1542,42; tell a drop-source; lies tab home 640,0; release; node tab -t floating; lies tab home 420,174'),
    ('a floating window has its place again', 'open a pointer drag; tell a open tab; node tab -t floating; to a 50 50; press; settle; tell a drag a tab; '
     'pointer_by 1500 0; lies tab side 1542,42; tell a drop-source; lies tab home 320,144; release; on side -'),
    ('it cancels, and its monitor is away', f'{GRAB_TAB}; ipc monitor HEADLESS-1 --enabled false; lies tab side 262,42; tell a drop-source; '
     'lies tab home away; release; focus -; ipc monitor HEADLESS-1 --enabled true; lies a home 2560,0; lies tab home 3200,0'),
    ('to a hidden subspace', f'{FLOAT}; node f -w far; lies f far hidden; focus a; ipc subspace -f far; lies f far 320,144; focus f; '
     'ipc subspace -f home; lies f far hidden; focus a'),
    ('while no monitor is here', f'{FLOAT}; monitors SIGHUP 2; monitors SIGHUP 1; monitors SIGHUP 0; lies f home away; node f -w far; lies f far away; node a -w side; lies a side away; '
     'open n; lies n home away; monitors SIGUSR2 1; lies n home 0,0; focus n; lies f far hidden; lies a side away; monitors SIGUSR2 2; lies a side 1280,0'),
    ('a sticky window', f'{STICKY}; node f -w side; lies f side 1600,144; focus -; {HERE}; node f -w home; lies f far 320,144; focus f; '
     'ipc subspace -f home; lies f home 320,144; node f -g sticky=off; ipc subspace -f far; lies f home hidden'),
    ('the pointer moves a sticky window to another monitor and back', f'{STICKY}; {GRAB}; pointer_by 900 0; lies f side 1220,144; focus f; {THERE}; '
     f'pointer_by -900 0; lies f far 320,144; focus f; {HERE}; {DROP}; ipc subspace -f home; lies f home 320,144; node f -g sticky=off; '
     'ipc subspace -f far; lies f home hidden'),
    ('it is sticky no more on another subspace', f'{STICKY}; node f -g sticky=off; lies f far 320,144; ipc subspace -f home; lies f far hidden; focus a'),
    ('it fills the monitor, and is not sticky so long', f'{STICKY}; node f -t fullscreen; lies f far 0,0; ipc subspace -f home; lies f far hidden; '
     'focus a; ipc subspace -f far; node f -t floating; lies f far 320,144; ipc subspace -f home; lies f home 320,144; focus a'),
    ('a fullscreen tile that nobody sees gets sticky', 'open a; node a -t fullscreen; ipc subspace -f far; lies a home hidden; node a -g sticky=on; '
     'lies a home hidden; focus -; node a -t floating; lies a far 320,144; focus a'),
    ('it gets a cell where it is', f'{STICKY}; node f -t tiled; lies f far 0,0; tree f; ipc subspace -f home; lies f far hidden; tree a; focus a'),
    ('it hides', f'{FLOAT}; node f -g sticky=on; node f -g hidden=on; lies f home hidden; focus a; ipc subspace -f far; lies f far hidden; focus -; '
     'node f -g hidden=off; lies f far 320,144; focus f; ipc subspace -f home; lies f home 320,144; focus a'),
    ('its monitor goes', f'{FLOAT}; node f -w side; node f -g sticky=on; ipc monitor HEADLESS-2 --enabled false; lies f side away; ipc subspace -f far; '
     'lies f side away; node f -g sticky=off; ipc monitor HEADLESS-2 --enabled true; lies f side 2880,144'),
    ('a window leaves the scratchpad on another monitor', 'open a; open p; ipc scratchpad move S; lies p - away; ipc monitor -f HEADLESS-2; '
     'ipc scratchpad toggle S; lies p - 1600,180; ipc scratchpad move; lies p side 1280,0; focus p; '
     'ipc monitor HEADLESS-2 --enabled false; lies p side away; focus a; ipc monitor HEADLESS-2 --enabled true; lies p side 2560,0; focus a'),
    ('a sticky window goes to the scratchpad and is a tile after it', f'{FLOAT}; node f -g sticky=on; node f -f; ipc scratchpad move S; '
     'lies f - away; focus a; ipc subspace -f far; lies f - away; ipc scratchpad toggle S; lies f - 320,180; ipc scratchpad move; '
     'lies f far 0,0; focus f; ipc subspace -f home; lies f far hidden; focus a'),
    ('a window goes to the scratchpad while the pointer moves it', f'{FLOAT}; {GRAB}; pointer_by 20 0; ipc scratchpad move S; pointer_by 900 0; '
     f'lies f - away; {DROP}; focus a; {HERE}; ipc scratchpad toggle S; lies f - 320,180; ipc scratchpad move; tree a|f'),
    ('a fullscreen tile goes to the scratchpad', 'open a; open p; node p -t fullscreen; lies p home 0,0; ipc scratchpad move S; tree a; '
     'ipc monitor -f HEADLESS-2; ipc scratchpad toggle S; lies p - 1600,180; ipc scratchpad move; lies p side 1280,0; is p state tiled'),
    ('the monitor of a fullscreen tile goes', f'{AB}; node b -t fullscreen; node b -w side; lies b side 1280,0; focus a; lies a home 0,0; '
     'ipc monitor HEADLESS-2 --enabled false; lies b side away; ipc monitor HEADLESS-2 --enabled true; lies b side 2560,0; is b state fullscreen; '
     'node b -t tiled; node b -w home; tree a|b'),
]

NEW = ' workspace("new", {"any"})'
UNOPENED = [('a window goes to a subspace that nobody opened, while no monitor is here', 'open a; monitors SIGHUP 0; node a -w new; '
             'lies a new away; monitors SIGUSR2 1; ipc subspace -f new; lies a new 0,0; focus a')]

# The monitor of m goes, so m is a guest on HEADLESS-1. That one goes too, and comes back.
GUEST = 'open a; ipc monitor -f HEADLESS-{0}; open m; monitors SIGHUP {1}; node m -f; lies m {2} 0,0; focus m'
AWAY = 'monitors SIGHUP 0; open n; lies n {0} away; monitors SIGUSR2 1; lies n {0} 640,0; lies m {0} 0,0; focus n; lies a {1} hidden'
JOINS = 'a window opens in the focused subspace of the last monitor, a guest, while none is here'
MAIL = 'workspace("home", {"HEADLESS-1"}) workspace("mail", {"HEADLESS-2", "any"})'
GUESTS_ONLY = 'workspace("mail", {"HEADLESS-2", "any"}) workspace("other", {"HEADLESS-2", "any"})'
GUESTS = [
    (JOINS, f'{GUEST.format(2, 1, 2)}; {AWAY.format(2, 1)}'),
    ('also one that floats, and the next one', f'ipc rule -a f state=floating; {GUEST.format(2, 1, 2)}; monitors SIGHUP 0; open f; lies f 2 away; open n; '
     'lies n 2 away; monitors SIGUSR2 1; lies f 2 320,144; lies n 2 640,0; focus n'),
    ('also where no window is', 'open a; ipc subspace -f 2; monitors SIGHUP 1; ipc subspace -f 2; focus -; monitors SIGHUP 0; open n; lies n 2 away; '
     'monitors SIGUSR2 1; lies n 2 0,0; focus n; lies a 1 hidden'),
    ('also where the last window closed', f'{GUEST.format(2, 1, 2)}; monitors SIGHUP 0; node m -c; gone m; open n; lies n 2 away; '
     'monitors SIGUSR2 1; lies n 2 0,0; focus n; lies a 1 hidden'),
]


if __name__ == '__main__':
    check([(LINES + SIDE, '3', PLACES), (LINES + NEW, '1', UNOPENED), ('', '2', GUESTS),
           ('', '3', [(f'{JOINS}: of three', f'{GUEST.format(3, 2, 2)}; monitors SIGHUP 1; {AWAY.format(2, 1)}')]),
           (MAIL, '2', [(f'{JOINS}: by a line', f'{GUEST.format(2, 1, "mail")}; {AWAY.format("mail", "home")}')]),
           (GUESTS_ONLY, '2', [(f'{JOINS}, and that has only guests', 'ipc monitor -f HEADLESS-2; open m; monitors SIGHUP 1; ipc subspace -f other; '
                                'monitors SIGHUP 0; open n; lies n other away; monitors SIGUSR2 1; lies n other 0,0; focus n; lies m mail hidden')])])
