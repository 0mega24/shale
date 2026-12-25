#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""What shale promises a script: each row is commands, and what they answer and change. A name in a row stands for the id
of the window, also in `a.parent`. A row starts on the empty subspace `home`; `far` is behind it."""
import json
import os
import re
import signal
import sys
from fnmatch import fnmatchcase
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, share  # noqa: E402
from stage import Stage  # noqa: E402
from stream import Stream  # noqa: E402

LINES = 'workspace("home", {"HEADLESS-1"}) workspace("far", {"HEADLESS-1"}) animation("x\\"\\\\\\1y", {})'
# Each one goes far past its end, and back.
LINES += ' animation("past", {%s})' % ', '.join(
    f'{kind} = {{tracks = {{"scale"}}, duration_ms = 250, curve = "cubic-bezier(0.1, 9, 0.9, 9)"}}' for kind in ('show', 'hide', 'geometry'))
SIDE = ' workspace("side", {"HEADLESS-2"})'
AB, ABC = 'open a; open b', 'open a; open b; open c'
WIDE = 'Bulk{:02}' + 'x' * 190
RULE = ('workspace=web monitor=DP-1 state=floating level=above go_to_window=on sticky=off minimized=off border=on opacity=0.8 '
        'corner=6 blur=on')

NODE = [
    ('selectors', f'{ABC}; node b -f; picks b focused; picks b focused.window; picks b focused.tiled; '
     'picks b focused.cell.!minimized; picks b focused -m focused -w focused; picks c last; '
     'picks c newest; picks c newest.local; picks c next; picks a prev; '
     'picks a west; picks c south; picks a biggest; refused no_such_node query -T -n focused.floating; '
     'refused no_such_node query -T -n focused.!cell; refused no_such_node query -T -n focused.~tiled; '
     'refused no_such_node query -T -n east; refused no_matching_node_to_focus node -f east'),
    ('filters', 'open a; ' + '; '.join(f'refused no_such_node query -T -n newest.{flag}; node a -g {flag}=on; picks a newest.{flag}; '
     f'refused no_such_node query -T -n newest.!{flag}' for flag in ('urgent', 'sticky', 'protected', 'marked', 'minimized'))),
    ('an id that is no node', f'{AB}; refused no_matching_node node 0xffffff -F horizontal; refused no_matching_node node 0xffffff -B; '
     'refused no_matching_node node 0xffffff -E; refused no_matching_node node 0xffffff -c; refused no_matching_node node 0xffffff -k; '
     'refused no_matching_node node a+wide.parent -F horizontal; refused no_matching_node node a+wide -g marked=on; '
     'refused no_matching_node node a+x -g marked=on; tree a|b; flags a; flags b'),
    ('no window for a command', '; '.join(f'refused no_matching_node node {change}' for change in (
        '-w far', '-m HEADLESS-1', '-n focused', '-s focused', '-l above', '-t floating', '-D focused east', '-z left 1 0', '-p east'))),
    ('floating leaves the tree and returns', f'{ABC}; node a -t floating; is a kind floating; tree b/c; '
     'node a -t tiled; is a kind tiled; tree a|(b/c)'),
    ('fullscreen twice', f'{AB}; node a -t fullscreen; is a kind fullscreen; tree b; node a -t fullscreen; is a kind tiled; tree a|b'),
    ('tiled ends fullscreen', f'{AB}; node a -t fullscreen; node a -t tiled; is a kind tiled; tree a|b'),
    # the tree
    ('a ratio is the share of that window', f'{AB}; node -r 0.3; tree a|0.7|b; box a 0 0 896 720; box b 896 0 384 720; node a -r 0.6; tree a|0.6|b'),
    ('mirror, balance and equal parts', f'{ABC}; node c -r 0.7; node a.parent -F vertical; tree (b/0.3/c)|a; node a.parent -F horizontal; '
     'tree (c/0.7/b)|a; node a.parent -F horizontal; node a.parent -F vertical; tree a|(b/0.3/c); '
     'node a.parent -B; tree a|0.33|(b/c); node a.parent -E; tree a|(b/c)'),
    ('the split above a window', f'{ABC}; node c.parent -F horizontal; tree a|(c/b); node b -F horizontal; tree a|(b/c); '
     'node focused.parent -r 0.7; tree a|0.3|(b/c); refused the_node_is_not_in_a_split node c.parent.parent -r 0.4; node b -r 0.6; tree a|0.3|(b/0.6/c); '
     'node c -E; tree a|0.3|(b/c); node a -B; tree a|0.33|(b/c); node a -E -F vertical; tree (b/c)|a; '
     'get query -T -n c.parent; has root.type split; has root.box.width 640; node c -p east; node c -r 0.2; '
     'tree (b/(c|0.2|.))|a; node east -r 0.8; tree (b/(c|0.2|.))|a; node c.parent -r 0.5; tree (b/(c|0.2|.))|a; node c.parent -F vertical; tree (b/(.|0.8|c))|a; node c.parent.parent -F horizontal; tree ((.|0.8|c)/b)|a'),
    ('a split has no id, and few commands take one', f'{ABC}; refused no_matching_node node c.parent.parent.parent -E; '
     'refused only_-r,_-F,_-E_and_-B node c.parent -f; refused only_-r,_-F,_-E_and_-B node c.parent -c; '
     'refused no_matching_node_to_go_beside node a -n c.parent; refused no_matching_node_to_focus node -f c.parent; '
     'refused comes_last node c.parent.cell -E; refused no_such_subspace subspace -f home.parent; '
     'refused no_such_monitor monitor -f HEADLESS-1.parent; node a -t floating; refused no_matching_node node a.parent -E; tree b/c'),
    ('a window in no split', f'{AB}; node b -t floating; ' + '; '.join(
        f'refused the_node_is_not_in_a_split node {name} {change}' for name in 'ab' for change in ('-r 0.3', '-E', '-B', '-F vertical'))),
    ('circulate', f'{ABC}; node -C forward; tree c|(a/b); node -C backward; tree a|(b/c)'),
    ('circulate on the subspace of the node', f'{ABC}; ipc subspace -f far; open x; open y; node a -C forward; tree x|y; '
     'refused no_matching_node node 0xffffff -C forward; tree x|y; ipc subspace -f home; tree c|(a/b)'),
    ('a slot beside the node that a command names', f'{AB}; node a -i; tree (a/.)|b; ipc subspace -f far; refused no_matching_node node 0xffffff -i; '
     'node b -i; tree -; node -i; tree .; ipc subspace -f home; tree (a/.)|(b/.)'),
    ('a cell has no flag and no level', 'open a; node -i; ' + '; '.join(
        f'refused the_node_is_a_cell_without_a_window node newest.!window {change}' for change in ('-g marked=on', '-g sticky', '-l above', '-t floating'))),
    ('an empty cell', 'open a; node -i; tree a|.; picks a newest.window; open b; tree a|b'),
    ('a preselection goes before an empty cell', 'open a; node -i; node a -f; node a -p west; open b; tree (b|a)|.; open c; tree (b|a)|c'),
    ('--split', 'open a; node --split east 3; tree a|.|.; open b; tree a|b|.; node b --split south 2; tree a|(b/.)|.; '
     'node a --split west 2; tree .|a|(b/.)|.@0.17,0.17,0.33,0.33; node a -E; tree .|a|(b/.)|.'),
    ('three siblings', f'open a; node --split east 3; open b; open c; tree a|b|c; box b 427 0 426 720; node b -r 0.5; '
     'tree a|b|c@0.25,0.5,0.25; node b -z right 64 0; box a 0 0 320 720; box b 320 0 704 720; box c 1024 0 256 720; node b -F vertical; '
     'tree c|b|a@0.2,0.55,0.25; node -C backward; tree b|a|c@0.2,0.55,0.25; node a -t floating; tree b|0.44|c; node a -t tiled; '
     'tree b|a|c@0.2,0.55,0.25; node b -E; node a -c; gone a; tree b|c; get query -T; has root.children.0.share 0.5*'),
    ('the pointer moves one edge of three', 'open a; node --split east 3; open b; open c; to b 400 100; hand modifiers 64; press 273; '
     'pointer_by -100 0; box b 427 0 326 720; box c 753 0 527 720; box a 0 0 427 720; pointer_by 5000 0; box b 427 0 725 720; '
     'box c 1152 0 128 720; release 273; hand modifiers 0; tree a|b|c@0.33,0.57,0.1'),
    ('one closes while the pointer moves its edge', 'open a; node --split east 3; open b; open c; to b 400 100; hand modifiers 64; press 273; '
     'pointer_by -100 0; box c 753 0 527 720; node c -c; gone c; pointer_by -100 0; tree a|0.57|b; release 273; hand modifiers 0'),
    ('a window opens beside the edge that the pointer moves', 'open a; open b; node a -f; to a 600 100; hand modifiers 64; press 273; '
     'pointer_by -100 0; open d; pointer_by -100 0; box a 0 0 440 360; box d 0 360 440 360; box b 440 0 840 720; release 273; hand modifiers 0'),
    ('or on the other side of it', 'open a; open b; to b 40 100; hand modifiers 64; press 273; pointer_by -100 0; node a -f; open d; '
     'pointer_by -50 0; box a 0 0 490 360; box d 0 360 490 360; box b 490 0 790 720; release 273; hand modifiers 0'),
    ('or between it and the window', 'open a; open b; to a 600 100; hand modifiers 64; press 273; pointer_by 300 0; node a -f; open d; '
     'pointer_by 10 0; box a 0 0 475 720; box d 475 0 475 720; box b 950 0 330 720; release 273; hand modifiers 0'),
    ('or in one of three', 'open a; node --split east 3; open b; open c; to b 400 100; hand modifiers 64; press 273; pointer_by -100 0; '
     'node b -f; open d; pointer_by 10 0; box a 0 0 427 720; box b 427 0 336 360; box d 427 360 336 360; release 273; hand modifiers 0'),
    ('one of two beside the edge closes', 'open a; open b; node a -f; open c; tree (a/c)|b; node b -f; to b 40 300; hand modifiers 64; '
     'press 273; pointer_by 60 0; node c -c; gone c; pointer_by 60 0; box a 0 0 760 720; box b 760 0 520 720; release 273; hand modifiers 0'),
    ('swap', f'{ABC}; node a -s c; tree c|(b/a); focus a; node b -g marked=on; node b -s c; flags b marked; flags c'),
    ('to a node', f'{ABC}; node a -n c; tree b/(c|a)'),
    ('drop', f'{AB}; node a -D b south; tree b/a; node a -D b north; tree a/b; refused already node a -D b north; '
     'refused -D_requires_SEL_and node a -D b; refused -D_requires_SEL_and node a -D b center'),
    ('move to a side', f'{AB}; node b -v west; tree b|a'),
    ('windows that opened on a hidden workspace', 'ipc rule -a a workspace=far; ipc rule -a b workspace=far; ipc rule -a c workspace=far; '
     'open a; open b; open c; is b kind tiled; is c kind tiled; node c -f; tree a|(b/c); focus c; node c -c; gone c; focus b; tree a|b'),
    ('half a pixel', f'{AB}; node a -r 0.146484375; box a 0 0 188 720; box b 188 0 1092 720'),
    ('a gap that has no room is smaller', f'{AB}; ipc config outer_gap 400; box a 400 359 240 1; box b 640 359 240 1; ipc config outer_gap 10000; box a 639 359 1 1; '
     'box b 640 359 1 1; ipc config outer_gap 0; ipc config inner_gap 10000; box a 0 0 1 720; box b 1279 0 1 720; ipc subspace -l monocle; '
     'ipc config gapless_monocle false; ipc config outer_gap 10000; box a 639 359 1 1; ipc subspace -l columns; settle; ipc subspace -l canvas; settle'),
    ('gaps take no room from a split', 'ipc config layout.min_window_width 600; ipc config outer_gap 100; open a; open b; is b kind tiled; tree a|b'),
    ('a fullscreen tile that moved has its place there', 'open a; node a -t fullscreen; node a -w far; ipc subspace -f far; open c; '
     'node a -t tiled; tree a|c'),
    ('a sticky window keeps its place in the tree', f'{AB}; node a -t floating; node a -g sticky=on; ipc subspace -f far; '
     'ipc subspace -f home; node a -g sticky=off; node a -t tiled; tree a|b'),
    ('no room for two', f'{AB}; ipc config layout.min_window_width 700; ipc config layout.min_window_height 400; '
     'refused no_room_for_two_windows_there node a -n b; refused no_room_for_an_empty_cell_there node -i; '
     'refused no_room_for_an_empty_cell_beside_that_node subspace --add-spacer a; tree a|b'),
    ('an option for one window alone', 'ipc rule -a a opacity=0.9; open a; open b; effects a 0.9 0 False; effects b 1.0 0 False; '
     'node a --override opacity=0.5 --override corner=7; effects a 0.5 7 False; effects b 1.0 0 False; overrides a corner=7 opacity=0.5; '
     'overrides b; ipc rule -a a opacity=0.7; effects a 0.5 7 False; node a --override opacity=0.6; effects a 0.6 7 False; '
     'node a --clear-override opacity; effects a 0.9 7 False; overrides a corner=7; refused has_no_override_of_opacity node a --clear-override opacity; '
     'node a --clear-override; effects a 0.9 0 False; overrides a; refused has_no_override node a --clear-override'),
    ('a scratchpad window and a private one', 'ipc rule -a s state=scratchpad; scratch s; node @s --override opacity=0.4 -f; overrides s opacity=0.4; '
     'open a; is a private False; node a --override private=hide; is a private True; node a --clear-override private; is a private False; '
     'ipc rule -a a private=black; is a private True; node a --override private=false; is a private False'),
    ('the focused window is minimized', f'{AB}; node b -f; node b -g minimized=on; focus a; node b -f; focus b; node -g minimized=toggle; focus a'),
    ('monocle has no split to resize', f'{AB}; ipc subspace -l monocle; refused monocle_has_no_split_to_resize node a -z right 40 0; '
     'ipc subspace -l tree; tree a|b; node a -z right 40 0; box a 0 0 680 720; box b 680 0 600 720; '
     'node a -z right 9000 0; box a 0 0 1152 720; box b 1152 0 128 720'),
    # the place of a floating window
    ('move and resize', 'ipc config border_width 0; open a; node -t floating; box a 320 144 640 432; '
     'refused a_number_from_-1000000_to_1000000,_got node -v 2000000 0; node -v 15 20; box a 335 164 640 432; node -z left 16 0; box a 351 164 624 432; node -z bottom 0 12; box a 351 164 624 444'),
    ('--place', 'ipc config border_width 0; start bar; tell bar layer bar top 20; open a; node -t floating; node --place 100,50,640x400; box a 100 70 640 400; '
     'node a --place -20,-40,640x400; box a 620 280 640 400; node a --place 50%,100%,50%x50%; box a 320 370 640 350; '
     'node a --place 9000,0,640x400; box a 640 20 640 400; '
     'refused --place_requires_X,Y,WIDTHxHEIGHT,_each_in_pixels_or_%,_got_\'1,2\' node a --place 1,2; refused _got_ node a --place 1,2,0x5; '
     'refused _got_ node a --place 1,2,3x4x5; refused _got_ node a --place 1,2,300%x5; refused --place_requires_X,Y,WIDTHxHEIGHT node a --place; '
     'node a -t tiled; refused --place_is_for_floating_windows node a --place 0,0,640x400; box a 0 20 1280 700'),
    ('why a window of a canvas does not move', f'{AB}; ipc subspace -l canvas; ipc config canvas.free_placement true; node b -t fullscreen; '
     'refused window_is_fullscreen node b -v 30 30; refused window_is_fullscreen node b --place 0,0,640x400; node b -t fullscreen; '
     'refused too_far_away node b -v 1000000 1000000; refused already_at_the_nearest_free_place node b -v 0 0; node b -t maximized; node b -v 0 30; is b maximized False'),
    # flags and layers
    ('urgent', 'open a; node -g urgent=on; flags a urgent; node -g urgent=off; flags a; node -g urgent=toggle; flags a urgent; '
     'node -g urgent; flags a'),
    ('layers', 'open a; ' + '; '.join(f'node -l {to}; is a level {to}' for to in ('below', 'normal', 'above'))),
    # the focus, and what is on the monitor
    ('hidden gives the focus away', f'{AB}; node a -f; focus a; node a -g minimized=on; focus b; node b -g minimized=on; focus -; '
     'node a -g minimized=off; focus a; node b -f; focus b; flags b'),
    ('only a window that is not hidden, on a subspace that is shown, is drawn', f'{AB}; node b -w far; '
     'is b visible False; node b -g minimized=on; is b visible False; node b -g minimized=off; is b visible False; '
     'node a -t floating; is a visible True; node a -g minimized=on; is a visible False; node a -t tiled; is a visible False; '
     'node b -w home; is b visible True; node a -D b east; is a visible False; node a -g minimized=off; is a visible True'),
    ('a move that hides the focused window', f'{AB}; node b -w far; node a -f; focus a; node a -n b; focus -; '
     'node a -w home; focus a; node b -w home; focus a; node a -w far; focus b; node a -w home; focus b; node b -w far; focus a'),
    ('swap with a hidden subspace', f'{AB}; node a -w far; node a -s b; is a visible True; is b visible False; on home a; '
     'on far b'),
    ('to a subspace', 'open a; node -w far; tree -; on home -; ipc subspace -f far; tree a; node -w home; tree -; '
     'ipc subspace -f home; tree a; refused no_such_workspace node -w none; node -m focused; refused no_such_monitor node -m none'),
    ] + [(f'{state} stays on its subspace', f'open a; node a -t {state}; on home a; on far -; ipc subspace -f far; '
          'on home a; on far -; is a visible False') for state in ('floating', 'fullscreen')] + [
    # close
    ('close and kill', f'{ABC}; node b -c; gone b; tree a|c; node newest.window -k; gone c; tree a'),
    # the preselection
    ('a preselection', 'open a; node -p east; tree a|.; node -o 0.75; tree a|0.75|.; open b; tree a|0.75|b'),
    ] + [(f'a preselection, then {action}', f'{AB}; node -p west; tree a|(.|b); node {action}; node -t tiled; tree {tree}')
         for action, tree in {
             '-n last': 'a|b', 'last -n focused': 'a|b', 'last -D focused west': 'a|b', '-t floating': 'a|b', '-C forward': 'b|a',
             'last -n west': 'a|b', 'last -s west': 'a|b', '-s west': 'a|b', 'west -s last': 'a|b', 'west -s focused': 'a|b'}.items()] + [
    ] + [(f'a preselection {side}', f'open a; node -p {side}; tree {tree}; node -p ~{side}; tree a')
         for side, tree in {'west': '.|a', 'east': 'a|.', 'north': './a', 'south': 'a/.'}.items()] + [
    ('the space of a preselection', f'{AB}; node -p west; refused no_matching_node_to_go_beside node -n west; '
     'refused node_is_the_space_of_a_preselection node west -p west; refused node_is_the_space_of_a_preselection node west -o 0.3; '
     'refused node_is_the_space_of_a_preselection node west -p ~west; refused no_matching_node node west -C forward -p west'),
    ('a new window takes the space with the focus', f'{AB}; node -p west; node -f west; open c; tree a|(c|b); node -k; gone c; '
     'tree a|b'),
    ('a void beside the space', f'{AB}; node -p west; node -f west; ipc subspace --add-spacer b; tree a|(.|b); open c; tree a|((./c)|b)'),
    ('no preselection for a floating window', 'open a; node -t floating; refused node_is_not_tiled node -p west; '
     'refused node_is_not_tiled node -o 0.3'),
    ] + [(f'after {action} the next action is for the same window', f'{AB}; node a -f; node {action} -g marked=on; flags a marked; flags b')
         for action in ('-v east', '-s last', '-D last south')]

CLOSED = 'refused the_overview_is_not_open overview select newest'
SUBSPACE = [
    ('subspaces', 'spaces home,far; focused subspace home; ipc subspace -f far; focused subspace far; '
     'ipc subspace -f last; focused subspace home; ipc subspace -f focused; focused subspace home; ipc subspace focused/far -f; focused subspace far; '
     'refused no_such_subspace subspace -f none'),
    ('layouts', 'open a; layouts tree; ipc subspace -l monocle; layouts monocle; ipc subspace -l next; layouts tree; ipc subspace -l prev; '
     'layouts monocle; ipc subspace -l tree; layouts tree'),
    ('empty leaves', 'ipc subspace --add-spacer; tree .; ipc subspace --add-spacer focused; tree .|.; open a; tree (./a)|.; node a -c; gone a; '
     'tree .|.'),
    ('swap', f'{AB}; ipc subspace home -s far; spaces home,far; tree -; on far a,b; ipc subspace -s far; tree a|b; '
     'ipc subspace -s focused; tree a|b; refused no_such_subspace subspace -s none'),
    ('one monitor', 'ipc monitor -f focused; refused no_such_monitor monitor -f none; refused invalid_mode monitor HEADLESS-1 --mode wide; '
     'refused other_monitor_settings monitor HEADLESS-1 --enabled false --scale 2; refused logical_monitor_actions monitor HEADLESS-1 --enabled false -f; '
     'refused no_such_monitor config -m none outer_gap 1; refused no_such_workspace config -w none outer_gap 1; refused no_such_monitor monitor none --scale 2'),
    ('the overview', 'refused not_one_of overview open --style gird; '
     'refused not_one_of overview open --filter all-desktops; open a; '
     'ipc overview open; ipc overview open; ipc overview select newest; ipc overview close; ipc overview close; '
     f'{CLOSED}; ipc overview toggle; ipc overview select newest; ipc overview toggle; {CLOSED}; '
     'ipc overview open --style workspaces --filter current-workspace; ipc overview select newest; ipc overview close; '
     f'{CLOSED}; ipc overview open --style switcher --reverse; ipc overview select newest; ipc overview close; {CLOSED}')]

QUERY = [
    ('nothing there', 'says {"version":6,"type":"tree","root":null} query -T; says {"version":6,"type":"tree","root":null} query -T -m focused -w focused; '
     'windows_are -; refused no_such_monitor query -m none -T; refused no_such_workspace query -w none -T; refused no_such_node query -n focused -T; '
     'refused query_requires_one_of query -m focused'),
    ('the effects', 'get query --effects; has version 6; has type effects; has renderer gles2; has opacity.enabled true; '
     'has opacity.default 1.0; has blur.enabled false; has blur.strength 10; '
     'has corner.configured_radius 0; has animation.enabled false; ipc config opacity.default 0.75; ipc config corner.radius 8; '
     'ipc config blur.enabled true; ipc config blur.strength 5; ipc config animation.profile slide-up; '
     'get query --effects; has opacity.default 0.75; has blur.enabled true; has blur.strength 5; '
     'has corner.configured_radius 8; has animation.enabled true; has animation.profile slide-up'),
    ('layer surfaces', 'says [] query --layer-surfaces; start bar; tell bar layer bar top 32; get query --layer-surfaces; has 0.namespace bar; has 0.layer top; '
     'has 0.monitor HEADLESS-1; has 0.box.width 1280; has 0.box.height 32; has 0.box.y 0; '
     'tell bar layer wall background 0 wall; get query --layer-surfaces; has 0.namespace bar; has 1.namespace wall; has 1.layer background; '
     'has 1.box.height 688; tell bar close bar; tell bar close wall; says [] query --layer-surfaces'),
    ('text in JSON', 'ipc config animation.profile x"\\\x01y; get query --effects; has animation.profile x"\\\x01y; get query -T')]

RULES = [
    ('the list', 'ipc rule -a a state=floating; says *a*state=floating rule -l; refused no_such_rule rule -r last+wide; '
     f'ipc rule -a A:main:Term {RULE}; says *a*A:main:Term*{RULE.replace(" ", "*")} rule -l; ipc rule -a b state=scratchpad; '
     'says *b*state=scratchpad rule -l; ipc rule -r last; says *a*A:main:Term*blur=on rule -l; ipc rule -r all; says - rule -l'),
    ('a list over 4096 bytes', '; '.join(f'ipc rule -a {WIDE.format(i)} state=floating' for i in range(40)) +
     '; says ' + ''.join(f'*{WIDE.format(i)}*' for i in range(40)) + ' rule -l'),
    ('state=floating', 'ipc rule -a b state=floating; ' + AB + '; is b kind floating; is a kind tiled; box b 320 144 640 432; tree a'),
    ('state=fullscreen', 'ipc rule -a a state=fullscreen; open a; is a kind fullscreen'),
    ('layer', 'ipc rule -a a level=above; open a; is a level above'),
    ('flags', 'ipc rule -a a protected=on marked=on; open a; flags a protected marked'),
    ('border', 'ipc rule -a a border=off; open a; flags a borderless'),
    ('the effects of all', 'ipc config opacity.default 0.6; ipc config corner.radius 9; open a; effects a 0.6 9 False'),
    ('the effects of one', 'ipc config opacity.default 0.6; ipc config corner.radius 9; ipc config blur.enabled true; '
     'ipc rule -a a opacity=0.8 corner=0 blur=on; open a; effects a 0.8 0 True'),
    ('blur for all but one', 'ipc rule -a a blur=off; ipc rule -a * blur=on; ipc config blur.enabled true; open a; open b; effects a 1.0 0 False; '
     'effects b 1.0 0 True'),
    ('effects of a window that is there', 'open a; effects a 1.0 0 False; ipc rule -a a opacity=0.7 corner=5 blur=on; effects a 0.7 5 False; '
     'ipc config blur.enabled true; effects a 0.7 5 True; ipc rule -r all; effects a 1.0 0 False'),
    ('subspace', 'ipc rule -a a workspace=far; open a; on home -; on far a; focused subspace home'),
    ('subspace and follow', 'ipc rule -a a workspace=far go_to_window=on; open a; on far a; focused subspace far; focus a')]

SCRATCH_AB = 'ipc rule -a a state=scratchpad; ipc rule -a b state=scratchpad'
SCRATCHPAD = [
    ('no window', 'ipc config scratchpad.command.music ; ipc scratchpad toggle; ipc scratchpad toggle music; ipc scratchpad toggle last; '
     'ipc scratchpad hide; ipc scratchpad hide music; ipc scratchpad cycle; refused no_matching_node node -c; '
     'refused no_focused_window_to_move scratchpad move'),
    ('a toggle that starts the program shows it', 'ipc rule -a a state=scratchpad; ipc config scratchpad.command.a true; ipc scratchpad toggle a; '
     'scratch a; focus -; windows_are -; ipc scratchpad move; windows_are a; focus a'),
    *[(f'the window that a toggle started needs no rule: {how}', f'open c; launch one a {how}; tell a open a; seen a; windows_are c; ipc scratchpad toggle one; '
       'seen -; ipc scratchpad toggle one; seen a; tell a open b; windows_are b,c; seen -') for how in ('direct', 'daemon', 'server', 'x11')],
    *[(f'a splash window before the window with the rule: {how}', f'open c; ipc rule -a a state=scratchpad; launch one a {how}; tell a open b; seen b; '
       'tell a open a; seen a; ipc scratchpad toggle one; seen -; ipc scratchpad toggle one; seen a') for how in ('direct', 'x11')],
    ('a rule with another state decides, not the toggle', 'ipc rule -a a state=floating; launch one a; tell a open a; windows_are a; seen -; focus a'),
    ('it is a scratchpad again after an unmap, but not once it was moved out', 'open c; launch one a x11; tell a open a; seen a; tell a unmap a; seen -; '
     'tell a open a; ipc scratchpad toggle one; seen a; windows_are c; ipc scratchpad move; windows_are a,c; tell a unmap a; tell a open a; windows_are a,c'),
    ('show and hide', 'open c; ipc rule -a a state=scratchpad; ipc rule -a b state=scratchpad; scratch a; scratch b; seen -; ipc scratchpad toggle a; '
     'seen a; ipc scratchpad hide; seen -; focus c; ipc scratchpad toggle a; ipc scratchpad hide a; seen -; ipc scratchpad toggle a; '
     'ipc scratchpad toggle; seen -; ipc scratchpad toggle last; seen a; ipc scratchpad move; tree c|a; ipc scratchpad toggle b; seen b; '
     'ipc scratchpad toggle b; seen -; ipc scratchpad cycle; seen b; ipc scratchpad move; tree c|(a/b)'),
    *[(f'two launches, the last one opens first: {first} and {last}', f'{SCRATCH_AB}; launch one a {first}; launch two b {last}; tell b open b; '
       'seen b; tell a open a; seen a; ipc scratchpad toggle two; seen b; ipc scratchpad toggle one; seen a')
      for first, last in (('direct', 'direct'), ('daemon', 'session'), ('server', 'server'), ('daemon', 'server'), ('direct', 'x11'))],
    ('a window of nobody before the one that was launched', f'{SCRATCH_AB}; launch one a; scratch b; seen b; tell a open a; seen a; '
     'ipc scratchpad toggle one; seen -; ipc scratchpad toggle one; seen a'),
    ('a second window of one launch leaves the other alone', f'{SCRATCH_AB}; ipc rule -a c state=scratchpad; launch one a; launch two b; '
     'tell a open a; tell a open c; tell b open b; seen b; ipc scratchpad toggle one; seen a; ipc scratchpad toggle two; seen b'),
    ('a launch that ended without a window', f'{SCRATCH_AB}; ipc config scratchpad.command.gone true; ipc scratchpad toggle gone; launch two b; '
     'tell b open b; seen b; ipc scratchpad toggle two; seen -; scratch a; seen a; ipc scratchpad toggle two; seen b; ipc scratchpad toggle gone; seen a'),
    ('launched again soon after its window closed', f'{SCRATCH_AB}; launch one a server; tell a open a; seen a; tell a close a; seen -; '
     'launch one a server; tell a open a; seen a'),
    # A window in front is the one that a user means, not the tile behind it.
    ('close the one in front', 'open c; ipc rule -a a state=scratchpad; ipc rule -a b state=scratchpad; ipc rule -a d state=scratchpad; scratch a; scratch b; '
     'scratch d; ipc scratchpad toggle a; ipc node -c; heard a closed a; settle; focus c; ipc scratchpad toggle b; ipc scratchpad hide; '
     'ipc scratchpad toggle b; ipc node focused -c; heard b closed b; '
     'ipc scratchpad toggle d; refused no_matching_node node focused.floating -c; ipc scratchpad hide; '
     'windows_are c; ipc node -c; heard c closed c'),
    ('a command takes one by its id', f'open c; {SCRATCH_AB}; scratch a; scratch b; node @a -f; seen a; focus -; node @b -f; seen b; '
     'ipc scratchpad hide; focus c; node @a -g protected; refused the_window_is_protected node @a -c; node @a -g protected=off; '
     'node @b -g marked; node @a -c; heard a closed a; node @b -w far; seen -; focus c; on far b; windows_are b,c; ipc subspace -f far; '
     'focus b; flags b marked; refused no_such_workspace node b -w none'),
    ('or by the keyboard', f'open c; {SCRATCH_AB}; scratch a; node @a -f; node -g protected; refused is_protected node -c; focus -; '
     'node -g protected=off; node -m HEADLESS-1; windows_are a,c; tree c|a; focus a'),
    ('a place of its own', f'open c; {SCRATCH_AB}; scratch a; node @a --place 0,0,50%x100%; seen -; node @a -f; seen a; '
     'placed a 0 0 640 720; ipc scratchpad hide; ipc scratchpad toggle a; placed a 0 0 640 720; node -g marked --place 100,50,320x200; '
     'placed a 100 50 320 200'),
    ('a place off the monitor', f'open c; {SCRATCH_AB}; scratch a; node @a --place 3000,0,320x200; node @a -f; placed a 960 0 320 200; '
     'node @a --place 900,0,320x200; ipc monitor HEADLESS-1 --mode 640x480; placed a 320 0 320 200; ipc monitor HEADLESS-1 --mode 1280x720; '
     'placed a 900 0 320 200; seen a'),
    ('a small place while it comes in', f'ipc config animation.profile past; {SCRATCH_AB}; scratch a; node @a --place 0,0,100%x100%; node @a -f; '
     'node @a --place 0,0,1x1; still; ipc scratchpad hide; still; node @a --place 0,0,1x1; node @a -f; node @a --place -900,-900,5000x5000; still; '
     'node @a --place 0,0,1x1; still; seen a'),
    ('a floating window and a tile on the way to a small box', 'ipc config animation.profile past; open a; node a -t floating; still; '
     'node a --place 0,0,100%x100%; still; node a --place 0,0,1x1; still; node a --place 0,0,100%x100%; node a -t tiled; open b; '
     'node b -r 0.95; still; node b -r 0.05; still; node a -t maximized; still; node a -t tiled; still; windows_are a,b'),
    # The size that it floats with is one that its client takes, and another layout changes nothing.
    *[(f'{program}: a window with {what} size floats, out of {where}', f'{before}; ipc config border_width 2; spawn w {program} {how}; {out}; '
       f'box w {box}; ipc config outer_gap 5; settle; box w {box}')
      for program in ('wayland', 'x11')
      for what, how, box in (('one', 'fixed', '538 283 204 154'), ('a least', 'size=704,504,0,0', '286 106 708 508'),
                             ('a largest', 'size=0,0,200,150', '538 283 204 154'))
      for where, before, out in (('the scratchpad', 'ipc rule -a w state=scratchpad', 'node @w -w home -t floating'),
                                 ('the tiles', 'open a', 'node w -t tiled; node w -t floating'), ('nowhere, by a rule', 'ipc rule -a w state=floating', 'settle'),
                                 ('nowhere, by a rule with a size', 'ipc rule -a w state=floating size=640x400', 'settle'))],
    # A client may send any number.
    *[(f'{program}: {name}', f'ipc config border_width 2; {steps.format(program=program)}')
      for program, wide in (('wayland', '322 144 636 432'), ('x11', '320 144 640 432')) for name, steps in (
        ('the largest number is no largest size', 'open a; spawn w {program} size=0,0,2147483647,2147483647; node w -t tiled; node w -t floating; '
         f'box w {wide}'),
        *[(f'the largest number as a least {side} ends nothing', f'open a; spawn w {{program}} size={least},0,0; node w -t tiled; '
           'node w -t floating; settle; ipc config outer_gap 5; settle; node w --kill; gone w; windows_are a')
          for side, least in (('width', '2147483647,1'), ('height', '1,2147483647'))],
        ('one size in the scratchpad', 'ipc rule -a w state=scratchpad; spawn w {program} fixed; ipc scratchpad toggle w; seen w; '
         'placed w 538 283 204 154'))],
    ('nothing is left for a command after the kill', f'open c; {SCRATCH_AB}; scratch a; refused no_matching_node node @a --kill --focus; '
     'windows_are c; focus c'),
    ('out of it without the focus, the view of a canvas stays', f'{SCRATCH_AB}; ipc subspace -l canvas; open c; open d; scratch a; node c -f; '
     'ipc subspace -v 0.25 0; box c -320 0 640 720; node @a -w home; focus c; box c -320 0 640 720'),
    ('a sticky one comes out of it and floats', 'open c; open a; node a -g sticky -t floating; ipc scratchpad move; '
     'node @a -w far -t floating; is a visible True; node a -f; focus a'),
    ('what it can not do has a reason', f'open c; {SCRATCH_AB}; scratch a; node @a -f; '
     'refused use_scratchpad_hide node -g minimized; refused it_shows_on_every_one node @a -g sticky; refused --place_sets_it node -v 5 5; '
     'refused --place_sets_it node @a -v west; refused --place_sets_it node @a -z left 5 5; refused -w_takes_it_out node -t floating; '
     'refused -w_takes_it_out node @a -s c; refused -w_takes_it_out node -l above; refused -w_takes_it_out node @a -n c; seen a'),
    ('kill the one in front', 'open c; open k; ipc scratchpad move; ipc scratchpad toggle last; seen k; ipc node -k; seen -; focus c; '
     'ipc scratchpad cycle; seen -; windows_are c'),
    ('to the tree and back', 'ipc rule -a a state=scratchpad; scratch a; windows_are -; ipc scratchpad toggle; ipc scratchpad move; tree a; flags a; '
     'ipc scratchpad move; tree -; ipc scratchpad toggle A; ipc scratchpad move; tree a; ipc scratchpad move; tree -; refused no_matching_node node -c'),
    ('a dialog in front moves with its window', 'open p; ipc scratchpad move S; ipc scratchpad toggle S; tell p open d child p; focus d; '
     'ipc scratchpad move; windows_are d,p; focus p; node d -f; node p -f'),
    ('a dialog gives the focus to its hidden window', 'open a; open p; ipc scratchpad move S; tell p open d child p; unseen p; '
     'node d -g minimized=off; node d -f; focus d; tell p close d; middle p HEADLESS-1; ipc scratchpad toggle S; unseen p; focus a'),
    ('a dialog of a hidden window waits with it', 'open p; ipc scratchpad move S; tell p open d child p; node d -g marked=on; unseen p; '
     'unseen d; focus -; ipc scratchpad toggle S; middle p HEADLESS-1; ipc scratchpad toggle S; focus -'),
    ('a modal dialog goes there without its window', 'open a; open p; tell p open d modal p; focus d; ipc scratchpad move S; unseen d; focus p; '
     'node a -f; node p -f; focus p; unseen d; ipc scratchpad toggle S; middle d HEADLESS-1; ipc scratchpad toggle S; focus p')]

# A key, its default and another value
KEYS = """border_width 0 7 bindings.chain_timeout_ms 1000 250 bindings.repeat_delay_ms 0 300 bindings.repeat_interval_ms 40 50
scratchpad.default - term idle.dim_color #00000090 #202020CC layout.min_window_width 80 120
layout.min_window_height 60 90 layout.min_window_width_ratio 0.10 0.15 layout.min_window_height_ratio 0.10 0.20 session.vt_switching true false xwayland.enabled true false pointer.modifier super alt
pointer.left_drag move focus pointer.middle_drag resize_side focus pointer.right_drag resize_corner focus opacity.enabled true false
border.fade_ms 0 150 border.turn_ms 0 6000 sticky_border_color - #E5C07B focused_border_color #5CC4C4 #5CC4C4,#C678DD,45deg
opacity.default 1.0 0.85 corner.radius 0 8 blur.enabled false true blur.strength -1 7 floating.width_ratio 0.5 0.4
floating.height_ratio 0.6 0.5""".split()
CONFIG = [
    ] + [(key, f'says {default} config {key}; ipc config {key} {other}; says {other} config {key}; '
          f'ipc config {key} {default if default != "-" else ""}; says {default} config {key}')
         for key, default, other in zip(KEYS[::3], KEYS[1::3], KEYS[2::3])] + [
    ('for a monitor or a subspace', 'ipc config border_width 7; says 7 config -m focused border_width; ipc config -m focused border_width 9; '
     'says 9 config -m focused border_width; says 7 config border_width; says 9 config -w focused border_width; '
     'ipc config -w focused border_width 11; says 11 config -w focused border_width; says 9 config -m focused border_width; ' +
     '; '.join(f'refused {key}_is_only_for_all_of_shale config {scope} focused {key} {value}' for scope in ('-m', '-w') for key, value in (
         ('xwayland.enabled', 'false'), ('zoom.max', '2'), ('animation.layer.bar', 'none'))) +
     '; refused hdr_is_for_a_monitor_and_not_for_a_workspace config -w focused hdr false; ipc config -m focused hdr false'),
    ('the cursor of a program', 'says 24 config cursor.size; refused invalid_value config cursor.size 7; ipc config cursor.theme Adwaita; '
     'ipc config cursor.size 48; says 48 config cursor.size; prints Adwaita_48 echo $XCURSOR_THEME $XCURSOR_SIZE'),
    ('a mistake', 'ipc config border_width 7; ' + '; '.join(
        [f"refused unknown_config_key_'{key}' config {scope}{key}{value}" for scope, key, value in (
            ('', 'overview.section_gap', ' 5'), ('', 'no_such.key', ''), ('', 'foo:border_width', ' 5'), ('-m focused ', 'no_such.key', ' 5'))] +
        [f"refused invalid_value_'{value}'_for_{key} config {scope}{key} {value}" for scope, key, value in (
            ('', 'border_width', 'banana'), ('', 'border_width', '5px'), ('', 'split_ratio', 'nan'), ('', 'split_ratio', '0.5x'),
            ('', 'blur.enabled', 'maybe'), ('', 'focused_border_color', '#12345'), ('-m focused ', 'border_width', 'wide'))] +
        [f"refused no_animation_'no' {command}" for command in (
            'config overview.animation no', 'config -m focused animation.profile no', 'rule -a a opacity=0.5 animation=no')] +
        [f'refused {why} rule -a a opacity=0.5 {word}' for why, word in (
            ("no_option_'opacty'", 'opacty=0.5'), ("no_option_'floating'", 'floating'), ("invalid_value_'half'_for_opacity", 'opacity=half'),
            ("invalid_value_'afloat'_for_state,_not_one_of:_tiled", 'state=afloat'), ("option_'sticky'_has_no_value", 'sticky'),
            ("invalid_value_'#112233,'_for_focused_border_color", 'focused_border_color=#112233, #445566'))]) +
     '; says - rule -l; says 7 config border_width; says 7 config -m focused border_width')]

WM = [
    ('bindings', 'says *{"keys":"super+Tab","command":"shalec_overview_toggle*}* wm --binds; ipc wm --bind super+q -- echo hi; '
     'ipc wm --bind super+r:h -- echo left; ipc wm --bind ~super+space -- echo replay; ipc wm --bind @space -- echo release; '
     'says *{"keys":"super+q","command":"echo_hi"}*super+r:h*~super+space*@space* wm --binds; ipc wm --unbind super+q; ipc wm --unbind super+r:h; '
     "ipc wm --unbind ~super+space; ipc wm --unbind @space; refused no_such_binding_'super+q' wm --unbind super+q; "
     'refused unknown_modifier wm --bind notamod+q -- echo bad; '
     'ipc wm --bind super+q --label Quit --repeat-delay 5 -- echo hi; says *{"keys":"super+q","command":"echo_hi","label":"Quit","repeat_delay_ms":5}* wm --binds; '
     'refused --bind_requires_COMBO wm --bind super+w --name x -- echo hi; '
     'refused --while-locked_is_for_one_key wm --bind super+w;h --while-locked -- echo hi; says *super+q* wm --binds; '
     'ipc wm --bind F5 --while-locked --label Mute -- echo mute; says *{"keys":"F5","command":"echo_mute","label":"Mute","while_locked":true}* wm --binds; ipc wm --unbind F5; '
     'ipc wm --bind swipe:3:up --label Up -- echo up; says *"label":"Up"* wm --binds; ipc wm --unbind swipe:3:up; ipc wm --unbind super+q')]

# The keyboard is with a window on the focused monitor, and only the user moves the focus to another one. `side` is on
# HEADLESS-2, the monitor on the right, and HEADLESS-3 has no workspace.
HERE, THERE = 'focused monitor HEADLESS-1', 'focused monitor HEADLESS-2'
MONITORS = [
    ('the monitor on a side', f'ipc monitor -f east; {THERE}; refused no_such_monitor monitor -f south; '
     f'ipc monitor -f west; {HERE}; ipc monitor east --scale 2; ipc monitor -f east; {THERE}'),
    ('a rule finds a monitor and a workspace as a command does', 'ipc rule -a a monitor=next; ipc rule -a b workspace=HEADLESS-2/side; '
     'ipc rule -a c workspace=last; ipc rule -a d monitor=none; open a; on side a; open b; on side a,b; ipc subspace -f far; ipc subspace -f home; '
     'open c; on far c; open d; on home d'),
    ('a window goes to the other monitor', f'{ABC}; node c -m next; focus b; {HERE}; node b -w side; focus a; {HERE}; node a -n c; focus -; '
     f'{HERE}; open d; focus d; on home d; on side a,b,c'),
    ('a window goes along with the focus', f'{AB}; node -m next -f; focus b; {THERE}; on side b; node -w home -f; focus b; {HERE}; '
     f'on home a,b; node -n a -f; focus b'),
    ('a floating one', f'{AB}; node b -t floating; node b -m next; focus a; {HERE}; node a -t floating; node a -w side; focus -; {HERE}'),
    ('a window moves over the edge', f'{AB}; node a -t floating; node b -t floating; ipc monitor -f HEADLESS-2; focus -; node a -v 1280 0; '
     f'focus a; {THERE}; node b -v 1280 0; focus a; ipc monitor -f HEADLESS-1; focus -; ipc monitor -f HEADLESS-2; focus a; '
     f'node a -v -1280 0; focus a; {HERE}'),
    # Partly off is fine.
    ('a command does not move a window off every monitor', f'open a; node a -t floating; box a 320 144 640 432; node a -v 9000 0; '
     f'box a 640 144 640 432; node a -v 0 -9000; box a 640 0 640 432; node a -v -1200 0; box a -560 0 640 432; focus a; {HERE}'),
    ('a client that makes itself small does not leave the monitor', f'open a; node a -t floating; node a -v -900 0; box a -580 144 640 432; '
     f'tell a size a 200 100; box a 0 310 200 100; focus a; {HERE}'),
    ('a window on a hidden subspace stays there with its middle off the monitor', f'open a; node a -t floating; node a -w far; '
     f'node a -v -800 0; box a -480 144 640 432; on far a; {HERE}'),
    ('a window with only a corner on the other monitor', f'open a; node a -t floating; node a -v 980 456; box a 1300 600 640 432; '
     f'on side a; focus a; {THERE}'),
    ('a monitor gets the focus in the overview', 'open a; ipc overview open; ipc monitor -f HEADLESS-2; ipc overview close; '
     f'is a focused False; focus -; {THERE}; open b; focus b; ipc overview open; ipc monitor -f HEADLESS-1; ipc overview close; '
     f'is a focused True; {HERE}'),
    ('a monitor gets the focus while a window is resized', f'{AB}; to b 100 100; hand modifiers 64; press 273; ipc monitor -f HEADLESS-2; '
     f'focus -; release 273; hand modifiers 0; focus -; {THERE}'),
    # An X11 menu has the keyboard while its window is on the screen, and is no window for a query.
    ('a menu, and its window goes to a hidden workspace', 'open a; x11 x; tell x open m menu child x; focus -; node a -g marked=on; focus -; '
     f'node x -w far; focus a; tell x close m; focus a; focused subspace home; {HERE}'),
    ('a menu, and its window goes to the other monitor', 'open a; x11 x; tell x open m menu child x; focus -; node x -w side; focus a; '
     f'is x visible True; tell x close m; focus a; {HERE}'),
    ('a menu, and its window goes to the scratchpad', 'open a; x11 x; ipc scratchpad move S; ipc scratchpad toggle S; tell x open m menu child x; '
     'ipc scratchpad toggle S; focus a; tell x close m; focus a'),
    ('a sticky window has the focus where nothing else is', 'open a; node a -g sticky=on; ipc subspace -f far; focus a; open b; focus b; '
     'node b -w home; focus a; ipc subspace -f home; focus b'),
    # `far` goes to that monitor and stays there.
    ('a scratchpad window on a monitor without a workspace', 'ipc rule -a p state=scratchpad; scratch p; ipc monitor -f HEADLESS-3; '
     'ipc scratchpad toggle p; ipc scratchpad move; focus p; box p 2560 0 1280 720'),
    # HEADLESS-2 comes back on the right of all.
    ('the monitor of a scratchpad window goes', 'open a; ipc monitor -f HEADLESS-2; open p; ipc scratchpad move S; ipc scratchpad toggle S; '
     'middle p HEADLESS-2; ipc monitor HEADLESS-2 --enabled false; middle p HEADLESS-1; ipc monitor HEADLESS-2 --enabled true; '
     'middle p HEADLESS-1'),
    ('a scratchpad window over the edge belongs to the monitor with the focus', 'ipc rule -a p state=scratchpad; scratch p; pad_on -; '
     'node @p --place 1200,0,600x200; node @p -f; placed p 1200 0 600 200; pad_on HEADLESS-1; ipc scratchpad hide; pad_on -; '
     'ipc monitor -f HEADLESS-2; node @p -f; placed p 2480 0 600 200; pad_on HEADLESS-2; ipc monitor HEADLESS-2 --enabled false; '
     'pad_on HEADLESS-1; ipc monitor HEADLESS-2 --enabled true; pad_on HEADLESS-1'),
    ('the monitor of a scratchpad window goes, and its dialogs come along', 'ipc monitor -f HEADLESS-2; open p; ipc scratchpad move S; ipc scratchpad toggle S; '
     'tell p open d child p; tell p open e child d; lies d side 1820,285; move 1620 200; press; release; ipc monitor HEADLESS-2 --enabled false; '
     'middle p HEADLESS-1; lies d home 540,285; lies e home 540,285; ipc monitor HEADLESS-2 --enabled true; middle p HEADLESS-1; lies d home 540,285'),
    ('the monitor of a scratchpad window changes', 'open p; ipc scratchpad move S; ipc scratchpad toggle S; ipc monitor HEADLESS-1 --position 5000,0; '
     'middle p HEADLESS-1; ipc monitor HEADLESS-1 --mode 1920x1080; middle p HEADLESS-1; ipc monitor HEADLESS-1 --mode 1280x720; '
     'ipc monitor HEADLESS-1 --position 0,0; middle p HEADLESS-1'),
    ('a menu, and the monitor of its window goes', 'open a; ipc monitor -f HEADLESS-2; x11 x; tell x open m menu child x; focus -; '
     f'ipc monitor HEADLESS-2 --enabled false; focus a; tell x close m; focus a; ipc monitor HEADLESS-2 --enabled true; focus a; {HERE}'),
    ('a monitor leaves while the pointer moves an edge on it', 'ipc subspace -f side; open a; node --split east 3; open b; open c; to b 400 100; '
     'hand modifiers 64; press 273; pointer_by -100 0; settle; tree a|b|c@0.33,0.25,0.41; ipc monitor HEADLESS-2 --enabled false; pointer_by 50 0; '
     'release 273; hand modifiers 0; ipc monitor HEADLESS-2 --enabled true; ipc subspace -f side; settle; tree a|b|c@0.33,0.25,0.41; node b -E; tree a|b|c'),
]

# `home` is on both monitors, and `side` can show on the second one instead.
SHARED = [
    ('a focus in monocle leaves the other monitor alone', f'{AB}; ipc subspace -l monocle; ipc subspace -f side; open c; '
     'node a -f; focus a; is c visible True; ipc subspace -l tree'),
    ('a setting of a workspace is for all its parts', 'ipc config outer_gap 0; open a; ipc monitor -f HEADLESS-2; open b; '
     'ipc config -w home outer_gap 20; box a 20 20 1240 680; box b 1300 20 1240 680'),
    ('layout.default', 'ipc config layout.default monocle; layouts monocle monocle; ipc config -w home layout.default tree; layouts tree tree'),
]


class Commands(Stage):
    def ids(self, args):
        """The arguments, with ids for names; `last` is the last rule. a+wide is over 32 bits, with the id of a in its
        low half."""
        if args[0] == 'rule':
            known = {'last': line.split(':')[0] for line in self.ipc('rule', '-l').splitlines()}  # noqa: B035
        else:
            known = {name: str(w['id']) for name, w in self.windows().items()}
            known |= {'@' + w['app_id']: str(w['id']) for w in self.state().windows.values() if w['state'] == 'scratchpad'}
        known |= {f'{name}+wide': str(int(node) + 2**32) for name, node in known.items()} | {
            f'{name}+x': node + 'x' for name, node in known.items()}
        parts = [arg.partition('.') for arg in args]
        return [known.get(name, name) + dot + rest for name, dot, rest in parts]

    def ask(self, *args):
        return self.ipc(*self.ids(args))

    def says(self, want, *command):
        """The lines of the answer, with a comma between them. A space of a line is a _."""
        got = ','.join(self.ask(*command).splitlines()).replace(' ', '_') or '-'
        assert got == want or fnmatchcase(got, want.replace('[', '[[]')), f'{command}: {got}, not {want}'

    def picks(self, want, selector, *scope):
        """The window that a selector finds."""
        root = json.loads(self.ask('query', '-T', *scope, '-n', selector))['root']
        assert root['window'] and root['window']['app_id'] == want, f'{selector} is {root}, not {want}'
        assert int(root['id'], 16) == self.windows()[want]['id'], root

    def focused(self, kind, want):
        got = self.state().focused(kind)
        assert got == want, f'the {kind} with the focus is {got}, not {want}'

    def spaces(self, want):
        got = ','.join(self.state().names())
        assert got == want, f'the subspaces are {got}, not {want}'

    def windows_are(self, want):
        got = ','.join(sorted(self.windows())) or '-'
        assert got == want, f'the windows are {got}, not {want}'

    def refused(self, why, *command):
        """The error has these words, with a _ for each space."""
        try:
            got = self.ask(*command)
        except Failed as error:
            assert why in str(error).replace(' ', '_'), f'{error}, not {why}'
            return
        raise AssertionError(f'{command} is not refused: {got}')

    def get(self, *command):
        self.answer = json.loads(self.ask(*command))

    def has(self, path, want):
        value = self.answer
        for key in path.split('.'):
            value = value[int(key) if isinstance(value, list) else key]
        value = value if isinstance(value, str) else json.dumps(value)
        assert fnmatchcase(value, want), f'{path} is {value}, not {want}: {self.answer}'

    def tree(self, want):
        """The tree of the subspace: a|b side by side, a/b above each other, . for an empty leaf. Children that are not
        equal have their shares: a|0.3|b for the first of two, a|b|c@0.5,0.2,0.3 for more."""
        def draw(node, inner=True):
            if node['type'] == 'cell':
                return node['window']['app_id'] if node['window'] else '.'
            line = '|' if node['split'] == 'vertical' else '/'
            shares = [child['share'] for child in node['children']]
            assert abs(sum(shares) - 1) < 0.001, shares
            texts = [draw(child) for child in node['children']]
            if max(shares) - min(shares) < 0.001:
                text = line.join(texts)
            elif len(shares) == 2:
                text = f'{texts[0]}{line}{shares[0]:.2g}{line}{texts[1]}'
            else:
                text = line.join(texts) + '@' + ','.join(f'{share:.2g}' for share in shares)
            return f'({text})' if inner else text
        root = self.query('-T')['root']
        got = draw(root, False) if root else '-'
        assert got == want, f'the tree is {got}, not {want}'

    def layouts(self, *want):
        """Of the subspace that each monitor shows."""
        got = [subspace['layout'] for subspace in self.state().subspaces.values() if subspace['shown']]
        assert got == [*want], f'the layouts are {got}, not {want}'

    def focus(self, want):
        got = [name + ('' if w['visible'] else ' (hidden)') for name, w in self.windows().items() if w['focused']]
        assert got == ([] if want == '-' else [want]), f'the focus is on {got}, not {want}'

    def overrides(self, name, *want):
        got = [f'{key}={value}' for key, value in sorted(self.record(name)['overrides'].items())]
        assert got == [*want], f'the overrides of {name} are {got}, not {want}'

    def effects(self, name, *want):
        effects = self.root(self.windows()[name]['id'])['effects']
        assert [str(effects[k]) for k in ('opacity', 'corner', 'blur')] == [*want], f'{effects}, not {want}'

    def scratch(self, name):
        """Opens a window that goes to the scratchpad, where no query finds it."""
        self.start(name)('open', name)

    def spawn(self, name, program, *how):
        """Opens a window of either program, with its size hints, wherever its rule puts it."""
        if program == 'x11':
            self.x11_display()
        self.start(name, program={'x11': 'X11_TEST_CLIENT_BIN', 'wayland': 'WAYLAND_CLIENT_BIN'}[program])('open', name, *how)
        self.wait(lambda: any(w['app_id'] == name for w in self.state().windows.values()), f'the window {name}')

    def launch(self, profile, name, how='direct'):
        """The scratchpad starts the program, which then opens its window with `tell`."""
        if how == 'server':  # another program, that it only calls
            self.bound.clear()
            self.ipc('config', f'scratchpad.command.{profile}', 'echo "token $XDG_ACTIVATION_TOKEN" >$BOUND')
            self.ipc('scratchpad', 'toggle', profile)
            self.wait(lambda: self.bound, 'the token')
            self.start(name)('token', name, self.bound[0].decode().partition(' ')[2] or '-')
            return
        pipes = [self.path/f'{len(self.clients)}.{end}' for end in ('in', 'out')]
        for pipe in pipes:
            os.mkfifo(pipe)
        stdin, stdout = [open(os.open(pipe, os.O_RDWR), mode, buffering=0) for pipe, mode in zip(pipes, ('wb', 'rb'))]
        program = 'X11_TEST_CLIENT_BIN' if how == 'x11' else 'WAYLAND_CLIENT_BIN'
        run = f'{os.environ[program]} <{pipes[0]} >{pipes[1]}'
        self.ipc('config', f'scratchpad.command.{profile}',
                 {'session': f'setsid {run}; true', 'daemon': f'({run} &)'}.get(how, f'{run}; true'))
        self.ipc('scratchpad', 'toggle', profile)
        # shale ends it with its other children.
        process = SimpleNamespace(stdin=stdin, stdout=stdout, poll=lambda: None, wait=lambda: None, **dict.fromkeys(('kill', 'send_signal'), lambda *_: None))
        self.named[name] = self.client(program, process)

    def x11(self, name):
        self.x11_display()
        self.start(name, program='X11_TEST_CLIENT_BIN')('open', name)
        self.wait(lambda: name in self.windows(), f'the window {name}')

    def tell(self, name, *words):
        self.named[name](*words)
        self.settle()

    def record(self, name):
        stream = Stream(self)
        stream.apply()
        stream.close()
        return next(w for w in stream.windows.values() if w['app_id'] == name)

    def lies(self, name, subspace, at):
        """Its subspace, and then the place on the screen, `hidden`, or `away` without a monitor. One of the scratchpad has no subspace."""
        def got():
            state = self.state()
            window = next(w for w in state.windows.values() if w['app_id'] == name)
            place = f'{window["box"]["x"]},{window["box"]["y"]}' if window['visible'] else 'hidden' if window['monitor'] else 'away'
            return state.subspaces[str(window['subspace'])]['name'] if window['subspace'] else '-', place
        self.until(lambda: got() == (subspace, at), lambda: f'{name} to be on {subspace} at {at}, not {got()}')

    def seen(self, want):
        """The scratchpad window that shows."""
        def got():
            return ','.join(w['app_id'] for w in self.state().windows.values() if w['state'] == 'scratchpad' and w['visible']) or '-'
        self.wait(lambda: got() == want, lambda: f'{want} to show, not {got()}')

    def placed(self, name, *want):
        """The box of a scratchpad window."""
        def got():
            return [str(self.record(name)['box'][k]) for k in ('x', 'y', 'width', 'height')]
        self.until(lambda: got() == [*want], lambda: f'{name} to be at {want}, not {got()}')

    def pad_on(self, want):
        """The monitor of the scratchpad window, for a client that had each patch."""
        def got():
            state = self.state()
            on = next(w['scratchpad_monitor'] for w in state.windows.values() if w['state'] == 'scratchpad')
            return state.monitors[str(on)]['connector'] if on else '-'
        self.until(lambda: got() == want, lambda: f'{want} to have it, not {got()}')

    def unseen(self, name):
        self.wait(lambda: not self.record(name)['visible'], f'{name} to hide')

    def middle(self, name, monitor):
        """A scratchpad window shows in the middle of this monitor."""
        window, area = self.record(name), next(m['box'] for m in self.state().monitors.values() if m['connector'] == monitor)
        middles = [(box['x'] + box['width'] // 2, box['y'] + box['height'] // 2) for box in (window['box'], area)]
        assert window['visible'] and middles[0] == middles[1], f'{name} is at {window["box"]}, on {area}'

    def gone(self, *names):
        self.wait(lambda: not set(names) & set(self.windows()), f'{names} to go')

    def on(self, subspace, want):
        got = ','.join(sorted(name for name, w in self.windows().items() if w['subspace']['name'] == subspace)) or '-'
        assert got == want, f'{got} on {subspace}, not {want}'

    def lines(self, *workspaces):
        """A new init.lua. home:1 is a workspace of HEADLESS-1; :1,any names a next choice, and :1+2 has two subspaces."""
        def names(part):
            return '{' + ', '.join(f'"HEADLESS-{name}"' if name.isdigit() else f'"{name}"' for name in part.split(',')) + '}'
        file = self.path/'config/shale/init.lua'
        lines = file.read_text().splitlines()[:2]  # those of the harness
        for workspace in workspaces:
            name, _, parts = workspace.partition(':')
            lines.append(f'workspace("{name}", {", ".join(map(names, parts.split("+")))})')
        file.write_text('\n'.join(lines))
        self.signal(signal.SIGUSR1)
        assert not self.config_errors(), self.config_errors()

    def by_monitor(self, *want, shown=False):
        """The subspaces of each monitor that is on, as home,far, in the order of the monitors."""
        state = self.state()
        got = [','.join(s['name'] for s in sorted(state.subspaces.values(), key=lambda s: s['order'])
                        if s['monitor'] == m['id'] and (s['shown'] or not shown)) or '-'
               for m in sorted(state.monitors.values(), key=lambda m: m['connector']) if m['awake']]
        assert got == [*want], f'the monitors have {got}, not {want}'

    def shows(self, *want):
        self.by_monitor(*want, shown=True)

    def monitor(self, connector, key, want):
        got = next(m[key] for m in self.state().monitors.values() if m['connector'] == connector)
        got = ','.join(map(str, got.values())) if isinstance(got, dict) else str(got)
        assert got == want, f'{key} of {connector} is {got}, not {want}'

    def at(self, name, *place):
        """`at a 2/far`: the monitor and the subspace of a window. Or, for the devices, a point in it."""
        if len(place) != 1:
            return super().at(name, *place)
        w = self.windows()[name]
        got = f'{(w["monitor"] or {"connector": "-"})["connector"][-1]}/{w["subspace"]["name"]}'
        assert got == place[0], f'{name} is at {got}, not {place[0]}'

    def prints(self, want, *command):
        """A program that shale starts, with its environment."""
        self.bound.clear()
        profile = f'p{len(want)}{self.reads}'
        self.ipc('config', f'scratchpad.command.{profile}', ' '.join(command) + ' >$BOUND')
        self.ipc('scratchpad', 'toggle', profile)
        self.wait(lambda: self.bound, f'the output of {command}')
        got = self.bound[0].decode().replace(' ', '_')
        assert fnmatchcase(got, want), f'{command} prints {got}, not {want}'

    def step(self, step):
        word, *args = step.split(' ')
        if word in ('node', 'ipc'):
            self.ask(*([word] if word == 'node' else []), *args)
        else:
            getattr(self, {'is': 'is_'}.get(word, word))(*args)

    def run(self, steps):
        step = 'the start'
        try:
            for step in steps.split('; '):
                self.step(step)
        except (AssertionError, KeyError, ValueError, Failed) as error:
            return f'{step}: {type(error).__name__} {error}'
        except Exception as error:  # shale is gone or hangs
            raise RuntimeError(f'{step}: {type(error).__name__} {error}') from error

    def lists(self):
        state = self.state()
        return self.ipc('rule', '-l'), self.ipc('wm', '--binds'), {m['connector']: m['box'] for m in state.monitors.values()}, \
            {d['name']: d['monitor'] for d in state.subspaces.values()}

    def clean(self, steps):
        """Whether shale is as at the start. A setting has no way back, and an empty leaf stays."""
        if re.search('ipc config|launch|--[pst]|lines|SIG', steps):
            return False
        for client in self.named.values():
            client.kill()
        self.named.clear()
        self.wait(lambda: not self.windows(), 'the windows to go')
        self.ipc('rule', '-r', 'all')
        self.ipc('subspace', '-f', 'home')  # and its monitor
        self.ipc('workspace', '-a', 'home')  # each part of it
        return not self.query('-T')['root'] and self.lists() == self.first and self.state().focused('monitor') == 'HEADLESS-1'


def check(tables):
    """tables: the lines of init.lua, how many monitors, and the rows."""
    failed = 0
    for word in sys.argv[1:]:
        if not any(word in row[0] for _, _, rows in tables for row in rows):
            sys.exit(f'no row has the name {word}')
    for lines, monitors, rows in tables:
        rows = [row for row in share(rows) if len(sys.argv) == 1 or any(word in row[0] for word in sys.argv[1:])]
        while rows:
            with Commands(lines, WLR_HEADLESS_OUTPUTS=monitors) as stage:
                stage.first = stage.lists()
                clean = True
                while rows and clean:
                    what, steps = rows.pop(0)
                    try:
                        if error := stage.run(steps):
                            failed += 1
                            print(f'RED {what}: {error}'[:900], file=sys.stderr)
                        clean = stage.clean(steps)
                    except Exception as error:
                        raise AssertionError(f'{what}: {type(error).__name__} {error}') from error
    assert not failed, f'{failed} rows are red'


if __name__ == '__main__':
    check([(LINES, '1', NODE + SUBSPACE + QUERY + RULES + SCRATCHPAD + CONFIG + WM), (LINES + SIDE, '3', MONITORS),
           (LINES.replace('}', '}, {"HEADLESS-2"}', 1) + SIDE, '2', SHARED)])
