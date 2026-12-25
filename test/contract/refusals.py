#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A wrong command says why in one line, shalec ends with 1, and nothing has changed. The other half of commands.py."""
import os
import shlex
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import HANG, share  # noqa: E402
from stage import Stage  # noqa: E402

# A has the focus, beside the cell EMPTY and B. FLOAT floats. FULL is fullscreen and protected, and alone. BIG is maximized
# beside SMALL. TAB and FRONT, which is fullscreen, are tabs. PAD is in the scratchpad. AWAY is on HEADLESS-3, which is
# off, and HEADLESS-2 is a mirror of HEADLESS-1.
SCENE = ('open A; open B; open FLOAT; node FLOAT -t floating; node A -f; ipc subspace --add-spacer; '
         'open FULL; node FULL -w alone -t fullscreen -g protected=on; open BIG; open SMALL; node BIG -w large; node SMALL -w large; node BIG -t maximized; '
         'open TAB; open FRONT; node TAB -w tabs; node FRONT -w tabs; node FRONT --tab TAB; node FRONT -t fullscreen; '
         'open AWAY; node AWAY -w away; ipc monitor HEADLESS-3 --enabled false; ipc monitor HEADLESS-2 --mirror HEADLESS-1; '
         'node A -f; ipc config -w home tabs.enabled false; ipc config layout.min_window_width 700; ipc config layout.min_window_height 700')
CONFIG = ''.join(f'workspace("{name}", {{"HEADLESS-1"}}) ' for name in ('home', 'alone', 'large', 'tabs', 'empty')) + '''
workspace("away", {"HEADLESS-3"}) rule("PAD", {state = "scratchpad"}) config("tabs.enabled", true)'''
BIND = '--bind requires COMBO [--label TEXT] [--while-locked] [--repeat-delay MS] [--repeat-interval MS] -- CMD...'
FREE = ' is for floating windows, and with canvas.free_placement for those of a canvas'
FULLSCREEN = 'the window is fullscreen: node -t fullscreen ends it'
PLACE = '--place requires X,Y,WIDTHxHEIGHT, each in pixels or %'
CELL = 'the node is a cell without a window'

# A window by its name, and LONG is a word of 300 bytes.
ROWS = [line.split(' ==> ') for line in f'''
nope ==> unknown subject 'nope'
node ==> node requires a flag
node A ==> node requires a flag
subspace ==> subspace requires a flag
monitor HEADLESS-1 ==> monitor requires a flag
workspace ==> workspace requires a flag
rule ==> rule requires -a/-r/-l
config ==> config requires a KEY
wm ==> wm requires a flag
scratchpad ==> scratchpad requires a verb
query -m focused ==> query requires one of -T/--devices/--layer-surfaces/--effects/--perf/--blur
lua ==> lua needs the NAME of a command
rule -r all 1 ==> unexpected trailing arguments to rule
config outer_gap 1 2 ==> unexpected trailing arguments to config
wm --stay-awake on off ==> unexpected trailing arguments to wm
scratchpad cycle PAD ==> unexpected trailing arguments to scratchpad
scratchpad toggle last PAD ==> unexpected trailing arguments to scratchpad
scratchpad move here there ==> unexpected trailing arguments to scratchpad
node -E A ==> unknown node flag '{{A}}'
node --nope ==> unknown node flag '--nope'
subspace --add-void ==> unknown subspace flag '--add-void': it is --add-spacer now
monitor --nope ==> unknown monitor flag '--nope'
workspace --nope ==> unknown workspace flag '--nope'
query --nope ==> unknown query flag '--nope'
rule --nope ==> unknown rule flag '--nope'
wm --nope ==> unknown wm flag '--nope'
overview --nope ==> unknown overview flag '--nope'
overview nope ==> unknown overview verb 'nope'
scratchpad nope ==> unknown scratchpad verb 'nope'
lua nope ==> no command 'nope': no command() in the config
node{' -E' * 17} ==> too many node actions
workspace{' -a home' * 9} ==> too many workspace actions

node LONG -f ==> argument '{'x' * 24}...' is too long (max 255 bytes)
node . -f ==> empty selector
node a.b.c.d.e.f.g.h.i.j.k.l -f ==> selector has more than 11 parts
node focused{'.tiled' * 9} -f ==> too many selector filters
node focused.nope -f ==> unknown selector modifier 'nope'
node focused.leaf -f ==> unknown selector modifier 'leaf': it is cell now
node focused.parent.tiled -f ==> '.parent' comes last in a selector, not '.tiled'

node nope -f ==> no matching node to focus
node AWAY -f ==> the monitor is not in use
node -w ==> -w requires a workspace selector
node -w nope ==> no such workspace
node nope -w home ==> no matching node
node EMPTY -w large ==> {CELL}
node -m ==> -m requires a monitor selector
node -m nope ==> no such monitor
node nope -m HEADLESS-1 ==> no matching node
node EMPTY -m HEADLESS-1 ==> {CELL}
node -n ==> -n requires a selector
node nope -n A ==> no matching node
node -n nope ==> no matching node to go beside
node EMPTY -n A ==> {CELL}
node FLOAT -n A ==> -n needs two tiled windows
node B -n A ==> no room for two windows there
node --tab ==> --tab requires a selector
node nope --tab A ==> no matching node
node --tab nope ==> no matching node to join
node EMPTY --tab TAB ==> {CELL}
node FLOAT --tab TAB ==> --tab needs two tiled windows
node B --tab A ==> tabs.enabled is false for this workspace
node --tab-show both ==> --tab-show requires next|prev
node --tab-show next ==> the window is not in a tab row
node --tab-order ==> --tab-order requires a number from 0, next or prev
node --tab-order -1 ==> --tab-order requires a number from 0, next or prev, got '-1'
node --tab-order 1 ==> the window is not in a tab row
node TAB --tab-order prev ==> the tab is at that end of its row
node --untab ==> the window is not in a tab row
node FRONT --untab ==> a fullscreen window stays in its row
node TAB --untab ==> no room for two windows there
node -s ==> -s requires a selector
node nope -s A ==> no matching node
node -s nope ==> no matching node to swap with
node -s FLOAT ==> -s needs two tiled windows
node BIG -s nope ==> no matching node to swap with
node SMALL -s nope ==> no matching node to swap with
node -g ==> -g requires FLAG[=on|off|toggle]
node -g nope ==> unknown window flag 'nope'
node -g hidden=on ==> unknown window flag 'hidden': it is minimized now
node -g borderless=on ==> unknown window flag 'borderless'
node -g sticky=maybe ==> invalid flag value 'maybe'
node -g LONG=on ==> flag name is longer than 31 bytes
node nope -g sticky ==> no matching node
node EMPTY -g sticky ==> {CELL}
node -l ==> -l requires below|normal|above
node -l top ==> invalid level 'top'
node nope -l above ==> no matching node
node EMPTY -l above ==> {CELL}
node -t ==> -t requires a state
node -t nope ==> invalid state 'nope'
node nope -t floating ==> no matching node
node EMPTY -t floating ==> {CELL}
node -p ==> -p requires [~]DIR
node -p up ==> invalid direction 'up'
node nope -p east ==> no matching node
node FLOAT -p east ==> the node is not tiled
node -o ==> -o requires a ratio
node -o 2 ==> -o requires a number from 0 to 1, got '2'
node nope -o 0.5 ==> no matching node
node -r ==> -r requires a ratio, next or prev
node -r 0.5x ==> -r requires a number from 0 to 1, got '0.5x'
node nope -r 0.5 ==> no matching node
node nope -r next ==> no matching node
node FLOAT -r 0.5 ==> the node is not in a split
node -r next ==> -r next|prev steps the width of a column: the node is in no subspace with the layout columns
node BIG -r next ==> -r next|prev steps the width of a column: the node is in no subspace with the layout columns
node -v 5 ==> -v requires DX DY or west|east|north|south
node -v 5 1e30 ==> -v requires a number from -1000000 to 1000000, got '1e30'
node nope -v 5 5 ==> no matching node
node nope -v east ==> no matching node
node -v 5 5 ==> -v DX DY{FREE}; use -v west|east|north|south for tiled
node BIG -v 5 5 ==> -v DX DY{FREE}; use -v west|east|north|south for tiled
node FULL -v 5 5 ==> {FULLSCREEN}
node -v north ==> nothing to move toward in that direction
node BIG -v north ==> nothing to move toward in that direction
node --place ==> {PLACE}
node --place 1,2 ==> {PLACE}, got '1,2'
node nope --place 0,0,9x9 ==> no matching node
node --place 0,0,9x9 ==> --place{FREE}
node BIG --place 0,0,9x9 ==> --place{FREE}
node FULL --place 0,0,9x9 ==> {FULLSCREEN}
node nope --pick-place ==> no matching node
node BIG --pick-place ==> --pick-place needs a tiled window that a monitor shows
node -D ==> -D requires SEL and north|south|east|west
node -D B ==> -D requires SEL and north|south|east|west
node -D B up ==> -D requires SEL and north|south|east|west
node nope -D A east ==> no matching node
node -D nope east ==> no matching node to drop on
node BIG -D nope east ==> no matching node to drop on
node FLOAT -D A east ==> -D/--drop moves tiled nodes
node -D FLOAT east ==> cannot drop there: target is not tiled, the order already holds, or no room
node -z left 5 ==> -z requires SIDE DX DY
node -z middle 5 5 ==> invalid resize side 'middle'
node -z left 5 nan ==> -z requires a number from -1000000 to 1000000, got 'nan'
node nope -z left 5 5 ==> no matching node
node FULL -z left 5 5 ==> -z resizes only tiled and floating windows
node BIG -z top 5 5 ==> no tiled split boundary on top side
node -F ==> -F requires horizontal|vertical
node -F both ==> invalid flip 'both'
node nope -F vertical ==> no matching node
node FLOAT -E ==> the node is not in a split
node -C ==> -C requires forward|backward
node -C left ==> invalid circulate direction 'left'
node nope -C forward ==> no matching node
node nope -c ==> no matching node
node FULL -c ==> the window is protected: node -g protected=off ends that, node -k kills it
node nope -k ==> no matching node
node nope -i ==> no matching node
node -i ==> no room for an empty cell there
node --split east ==> --split requires DIR COUNT
node --split up 2 ==> invalid split direction 'up'
node --split east 2.5 ==> --split count must be an integer
node --split east 1 ==> --split count must be at least 2
node --split east 257 ==> --split count must be at most 256
node nope --split east 2 ==> no matching node
node --split east 2 ==> cannot split node
node --override ==> --override requires OPTION=VALUE
node --override nope=1 ==> no option 'nope'
node --override opacity ==> option 'opacity' has no value
node --override opacity=loud ==> invalid value 'loud' for opacity
node --override size=20x20 ==> --override cannot change 'size' of an open window: node --place does that
node --override animation=nope ==> no animation 'nope'
node nope --override opacity=0.5 ==> no matching node
node EMPTY --override opacity=0.5 ==> {CELL}
node --clear-override ==> the window has no override
node --clear-override opacity ==> the window has no override of opacity
node A.parent -c ==> only -r, -F, -E and -B act on a split
node PAD -g minimized ==> a scratchpad window cannot be minimized; use scratchpad hide
node PAD -g sticky ==> a scratchpad window belongs to no workspace; it shows on every one
node PAD -w nope ==> no such workspace
node PAD -m nope ==> no such monitor
node PAD -v 5 5 ==> a scratchpad window has a place of its own: --place sets it
node PAD -t floating ==> this needs a window of a workspace, and it is in the scratchpad: -w takes it out

subspace nope -l tree ==> no such subspace
subspace -f nope ==> no such subspace
subspace -f away ==> the monitor is not in use
subspace -s ==> -s requires a selector
subspace -s nope ==> no such subspace
subspace -l ==> -l requires tree|monocle|columns|canvas|NAME|next|prev
subspace -l scroll ==> no layout 'scroll': it is columns now
subspace -v 1 ==> -v requires DX DY
subspace -v 1 5000 ==> -v requires a number from -1000 to 1000, got '5000'
subspace -v 1 1 ==> only a canvas has a view to move
subspace --add-spacer nope ==> no matching node
subspace --add-spacer ==> no room for an empty cell beside that node

monitor -f nope ==> no such monitor
monitor -f HEADLESS-3 ==> the monitor is not in use
monitor -n ==> -n requires a name
monitor nope -n left ==> no such monitor
monitor --mode ==> --mode requires WxH[@RATE[Hz]]
monitor --mode wide ==> invalid mode 'wide'
monitor nope --scale 2 ==> no such monitor
monitor --scale ==> --scale requires a factor
monitor --scale 9 ==> --scale requires a factor from 0.5 to 8.0, got '9'
monitor --position ==> --position requires X,Y
monitor --position 1 ==> --position requires X,Y, each from -1000000 to 1000000, got '1'
monitor --transform ==> --transform requires a value
monitor --transform 45 ==> invalid transform '45'
monitor --vrr yes ==> --vrr requires off, on or fullscreen
monitor --vrr on ==> HEADLESS-1 has no variable refresh rate
monitor --enabled yes ==> --enabled requires true or false
monitor --enabled false --scale 2 ==> --enabled false cannot be combined with other monitor settings
monitor --enabled false -f ==> --enabled false cannot be combined with logical monitor actions
monitor --awake maybe ==> --awake requires true or false
monitor nope --awake true ==> no such monitor
monitor HEADLESS-3 --awake true ==> HEADLESS-3 is not enabled
monitor all --scale 2 ==> 'all' goes only with --awake
monitor HEADLESS-2 --primary ==> only a connected, unmirrored monitor can be primary
monitor --mirror ==> --mirror requires a source monitor selector or off
monitor nope --mirror off ==> no such monitor
monitor --mirror nope ==> no such monitor
monitor --mirror HEADLESS-1 ==> a monitor cannot mirror itself
monitor --mirror HEADLESS-3 ==> both monitors must be on
monitor --zoom ==> --zoom requires +, -, off or a number from 1
monitor --zoom 0.5 ==> --zoom requires +, -, off or a number from 1, got '0.5'
monitor --zoom 2 ==> the zoom is off: set zoom.max

workspace -f ==> -f requires a workspace NAME, next, prev or last
workspace -a ==> -a requires a workspace NAME, next, prev or last
workspace -f last ==> there is no last workspace
workspace -f nope ==> no such workspace 'nope'
workspace --close empty ==> the workspace 'empty' has no window to close
workspace --minimize empty ==> the workspace 'empty' has no window to minimize
workspace --close alone ==> each window of the workspace 'alone' is protected and stays

query -T -m ==> -m requires a monitor selector
query -T -m nope ==> no such monitor
query -T -w ==> -w requires a workspace selector
query -T -w nope ==> no such workspace
query -T -n ==> -n requires a node selector
query -T -n nope ==> no such node

rule -a ==> -a requires PATTERN [OPT...]
rule -a a nope=1 ==> no option 'nope'
rule -a a opacity=0.5 LONG ==> no option '{'x' * 63}'
rule -a a {' '.join(['workspace=' + 'y' * 60] * 8)} ==> rule options are too long (max 511 bytes)
rule -a a animation=nope ==> no animation 'nope'
rule -r ==> -r requires INDEX|all
rule -r 7 ==> no such rule '7'

config nope ==> unknown config key 'nope'
config outer_gap wide ==> invalid value 'wide' for outer_gap
config -m ==> -m requires a selector
config -m nope outer_gap 1 ==> no such monitor
config -w ==> -w requires a selector
config -w nope outer_gap 1 ==> no such workspace
config -i ==> -i requires the name of an input device or type:TYPE
config -i '' outer_gap ==> the name of the input device is empty
config -i mouse outer_gap 1 ==> 'outer_gap' is not a setting of one device
config -i board keyboard.layout nope ==> the keyboard settings of 'board' do not produce a valid keymap (layout 'nope')
config keyboard.layout nope ==> the keyboard settings do not produce a valid keymap (keyboard.layout 'nope')
config layout.default nope ==> no layout 'nope'
config animation.profile nope ==> no animation 'nope'

wm -i ==> -i requires the name of an input device or type:TYPE
wm -i '' ==> the name of the input device is empty
wm -i pad ==> -i DEVICE goes before --map-position
wm -i pad --binds ==> -i DEVICE goes with --map-position, not '--binds'
wm --map-position ==> --map-position requires pointer|window|config
wm --map-position nope ==> --map-position requires pointer|window|config, not 'nope'
wm --map-position window ==> no touch screen or tablet has an input.map_size
wm --bind a b ==> {BIND}
wm --bind a --nope -- b ==> {BIND}
wm --bind a --label '' -- b ==> --label requires 1 to 127 bytes of text
wm --bind a --repeat-delay soon -- b ==> --repeat-delay must be an integer of 0 or more
wm --bind a --repeat-interval -1 -- b ==> --repeat-interval must be an integer of 0 or more
wm --bind a --{' b' * 17} ==> --bind takes at most 16 CMD arguments
wm --bind nope+a -- b ==> unknown modifier 'nope'
wm --bind 'a;b' --while-locked -- c ==> --while-locked is for one key with its modifiers, not for 'a;b'
wm --unbind ==> --unbind requires a COMBO
wm --unbind nope ==> no such binding 'nope'
wm --keyboard-layout ==> --keyboard-layout requires next|prev|NAME
wm --stay-awake ==> --stay-awake requires on|off|toggle
wm --stay-awake maybe ==> --stay-awake requires on|off|toggle, not 'maybe'

overview --style ==> --style requires a value
overview --style rows ==> invalid value 'rows' for overview.style, not one of: workspaces windows switcher: it is windows now
overview select ==> overview select takes one value
overview search a b ==> overview search takes one value
overview select A ==> the overview is not open
overview search a ==> the overview is not open
'''.splitlines() if line]


class Refusals(Stage):
    def there(self):
        """All that a command can change: the stream has a revision for each change."""
        return [self.state().revision, self.ipc('rule', '-l'), self.ipc('wm', '--binds'),
                *(self.ipc('config', key) for key in ('outer_gap', 'layout.default', 'animation.profile', 'keyboard.layout'))]


with Refusals(CONFIG, WLR_HEADLESS_OUTPUTS='3') as stage:
    client = stage.start('client')
    stage.do(SCENE.replace('open ', 'client: open '))
    client('open', 'PAD')
    stage.wait(lambda: any(w['app_id'] == 'PAD' for w in stage.state().windows.values()), 'the window PAD')
    stage.rest()
    ids = {w['app_id']: str(w['id']) for w in stage.state().windows.values()} | {'EMPTY': 'newest.local.!window', 'LONG': 'x' * 300}
    wrong, before = [], stage.there()
    for command, want in share(ROWS):
        words = [ids.get(name, name) + dot + rest for name, dot, rest in (word.partition('.') for word in shlex.split(command))]
        words = [word.replace('LONG', ids['LONG']) for word in words]
        done = subprocess.run([os.environ['SHALEC_BIN'], *words], env=stage.env, capture_output=True, text=True, timeout=HANG)
        got = (done.returncode, done.stdout, done.stderr)
        if got != (1, '', want.format(**ids) + '\n'):
            wrong.append(f'{command}: {got}, not {want}')
        if (now := stage.there()) != before:
            wrong.append(f'{command}: it changes {[pair for pair in zip(before, now) if pair[0] != pair[1]]}')
        before = now
    assert not wrong, f'{len(wrong)} are wrong:\n' + '\n'.join(wrong)
