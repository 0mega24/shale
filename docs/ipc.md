# IPC specification

The contract of the `shalec` socket. A client can be written from this page alone. The commands follow bspwm. The
[event stream](stream.md) is the newer interface: it has the full state and takes the same commands. This socket leaves
with stage 8 of the [roadmap](roadmap.md#stages).

A change of a verb, a flag or a JSON shape changes this page in the same pull request. `make docs-check` compares the
names here with the code.

## 1. Socket

- `$XDG_RUNTIME_DIR/shale-socket`, a Unix stream socket with mode 0600. When a shale already answers there, a second one
  (nested) takes `shale-socket-<pid>`. Programs that shale starts have the path in `SHALE_SOCKET`, and `shalec` uses it.
- Shale removes its own socket at the end, and replaces one that a crash left behind.
- One request for each connection: send it, read the answer, close.

## 2. Wire format

### Request framing

```
uint32 length   (little-endian, byte count of payload that follows)
bytes  payload  (argv[0] '\0' argv[1] '\0' ... argv[n] '\0')
```

`shalec node -f west` is sent as one write: a 4-byte length prefix
followed by `node\0-f\0west\0`.

### Response framing

```
uint8  status    (0 = ok, 1 = parse error, 2 = execution error)
uint32 length    (little-endian, byte count of payload; 0 if none)
bytes  payload   (present only when length > 0)
```

- `status = 0`, no payload — command succeeded, nothing to report.
- `status = 0`, payload present — command succeeded and returned data
  (`query`, `config get`, `wm --binds`).
- `status = 1` — the argument grammar didn't parse. Payload is a one-line
  human-readable error, no trailing newline.
- `status = 2` — the grammar parsed but execution failed (bad selector, no
  matching node, etc). Payload is a one-line human-readable error.
- A malformed frame closes the connection without a status: a cut length, a length over 1 MiB, a payload whose last byte
  is not `\0`, or invalid UTF-8.
- `status = 1` also comes for more than 64 arguments, an unknown subject or flag, and an argument or a list that is too
  long. No value is cut.
- An answer over 1 MiB becomes `status = 2` with `response too large`.
- The text of an error is for people. Only the status is part of the contract.

| Value | Limit in bytes |
|---|---|
| workspace, monitor and scratchpad profile name; `monitor --mode`; `subspace -l` | 63 |
| selector | 255, 127 for each name in it, 11 parts between dots |
| `config` key | 127 |
| `config` value; `overview search`; `rule -a` pattern; `--bind` and `--unbind` combo; each argument of `--bind` | 255 |
| `rule -a` options, joined with spaces; `overview --action` | 511 |
| `overview --filter`; `overview --mode`; `rule -r` | 31; 15; 15 |

At most 16 arguments for `--bind`.

## 3. Version

Each JSON answer has `version`, now **4**. It goes up when a field, a flag or the framing leaves or changes its meaning. A
new field does not raise it, so ignore fields that you do not know.

## 4. Selectors

For `node`, `subspace` and `monitor`, as in bspwm.

| Form | Meaning |
|---|---|
| `focused` | the focused node/subspace/monitor (default if omitted) |
| `last` | the previously focused one. A subspace that waits and a monitor without an output do not count, and the subspaces of one workspace count as one. Without an earlier one the command fails, as for a name that does not exist |
| `newest` | most recently created (node selectors only). A preselected space is as old as its cell |
| `biggest` | largest by area (node selectors only) |
| `next` / `prev` | adjacent in the natural ring order |
| `west` / `east` / `north` / `south` | directional, node selectors only |
| `<NAME>` | an explicit subspace or monitor name |
| `<NAME>.local` | scoped to the current monitor/subspace |
| `0x<ID>` | a subspace by its id (a window's `subspace.id` in `query --windows`) on any monitor; reaches a guest subspace that shares its name after an unplug |
| `<MONITOR>/<NAME>` | a subspace name scoped to an explicit monitor; the monitor part may also be `focused`, `next`, `prev`, or an ordinal such as `^2` |
| `.<modifier>` | a filter, e.g. `.floating`, `.tiled`, `.hidden`, `.urgent`, `.leaf`, `.window` |
| `.[~\|!]<modifier>` | per-segment negation: prefix any dot-chained modifier with `~` or `!` (both accepted) to require it be false, e.g. `next.local.leaf.!hidden` or `focused.~tiled` |
| `.parent` | node selectors only: one step up, to the split that the node is in. It comes last, and each more goes one split higher: `focused.parent.parent` |

Each part after a dot is one more filter: `next.local.leaf.!hidden` is the next leaf on this subspace that is not hidden.
Without a word before it, a filter is for the focused one: `~floating` is the focused node, if it does not float.

The filters are `floating`, `tiled`, `hidden`, `urgent`, `leaf`, `window`, `sticky`, `locked` and `marked`. A window of the
scratchpad is in no tree, so no node selector finds it.

A split has no id: a window of it names it, as in `node 12.parent -F horizontal`. Only `-r`, `-F`, `-E`, `-B` and `query -T -n`
take one. On a window or an empty cell `-F`, `-E` and `-B` mean the split that it is in. `-r` is the share of the node itself in
the split above it. A node in no split gives `node is in no split`.

A monitor also has its connector (`HDMI-A-1`) and its identity, `<MAKE>:<MODEL>:<SERIAL>`, as selectors. The identity stays
the same on another port. A monitor without a usable EDID is `unknown:unknown:<connector>`, and one without a serial
`<MAKE>:<MODEL>:<connector>`: on another port these are new monitors.

## 5. Commands

### `node` — windows and the cells of the tree

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[DIR\|SEL]` | focus a node, optionally by direction or selector. This shows a hidden window (event `node_flag`), as a click in a taskbar does; while the session is locked it stays hidden. While a layer surface holds the keyboard exclusively the answer is `ok` and the last request waits: when no layer holds it any more, the subspace of the window is shown and the window gets the focus. A new window that would get the focus counts as a request too. A later `subspace -f` or `monitor -f` takes its place |
| `-w`, `--to-workspace` | `SEL` | move the node to a workspace: `3`, or `desk/3` for its subspace on that monitor. The focused monitor stays with `-w`, `-m` and `-n`: when the focused window leaves it, the keyboard goes to the next window there, or to none. With `-f` after it the window keeps the keyboard, and its monitor is the focused one |
| `-m`, `--to-monitor` | `MONITOR_SEL` | move the node to a monitor |
| `-n`, `--to-node` | `SEL` | reinsert a tiled node beside a tiled target, on the target's subspace; refused when the target has no room for two windows of the minimum size (`layout.min_window_*`) |
| `-s`, `--swap` | `SEL` | swap two tiled nodes' positions in their trees; each window keeps its effects, layer and flags |
| `-g`, `--flag` | `FLAG[=on\|off\|toggle]` | set `hidden`, `sticky`, `locked`, `marked`, `urgent` |
| `-l`, `--layer` | `below\|normal\|above` | stacking layer |
| `-t`, `--state` | `tiled\|pseudo_tiled\|floating\|fullscreen` | window state. A tiled window returns to its place after `fullscreen` or `floating`. The other windows keep their size under a fullscreen window and fill the space of a floating one. Each state ends maximize; only a floating window can maximize itself. A `pseudo_tiled` window has a tile, and in the middle of it the size that it floats with, cut to the tile. |
| `-p`, `--presel-dir` | `[~]DIR` | set/cancel the preselection direction on a tiled window or an empty leaf. The preselection ends when its window leaves the tree, a window, a void or a leaf takes its space (`-n`, `-s` or `-i` at the space, or a new window) or is put beside its window, and with `-C`. A window that takes the space leaves no empty leaf behind. The preselected space itself takes no `-p` or `-o`; a leaf from `-i` does |
| `-o`, `--presel-ratio` | `RATIO` | set the split ratio (0.0-1.0) of the preselection, on the same nodes as `-p` |
| `-r`, `--ratio` | `RATIO` | set the share of the node in its split (0.0-1.0). The others share the rest, in the proportion that they have. `12.parent` is the split that window 12 is in, beside its own neighbors |
| `-v`, `--move` | `DX DY\|DIR` | `DX DY` (pixels, -1000000 to 1000000) nudges a floating node. `DIR` (`west`/`east`/`north`/`south`) moves like a pointer drag: a tiled node drops onto the neighbour's facing edge, swaps when that order already holds, and at the monitor edge crosses to the adjacent monitor (an empty subspace takes it whole); a floating node moves `move_step` pixels |
| `-D`, `--drop` | `SEL [ZONE]` | drop a tiled node on a tiled target exactly as a drag does: `center` (default) swaps, `north`/`south`/`east`/`west` reinserts beside the target on that side; rejected when the order already holds or no split fits |
| `-z`, `--resize` | `SIDE DX DY` | resize a floating side, or move the edge of a tile on that side: only the two beside it change their size (`DX`, `DY`: pixels, -1000000 to 1000000). A boundary stops at the minimum size of the windows. Refused for a tile in `monocle`, which shows no boundary |
| `-F`, `--flip` | `horizontal\|vertical` | turn around the order of the children of a split, and of all splits below it. Each keeps its share |
| `-E`, `--equalize` | | give all children of a split the same share, and so in all splits below it. `.parent` up to the top split takes the whole subspace |
| `-B`, `--balance` | | give each leaf below a split the same room |
| `-C`, `--circulate` | `forward\|backward` | rotate node order without changing splits |
| `-c`, `--close` | | send a close request to the client. A `locked` window refuses it with an error; `-k` still works |
| `-k`, `--kill` | | force-remove the node (`SIGKILL` for the owning client) |
| `-i`, `--insert-receptacle` | | insert an empty placeholder leaf at the selected position; refused without room for two |
| `--chord` | `[DIR]` | keyboard drag-and-drop for a tiled node: the next direction key (`h/j/k/l` or arrows) picks the drop target exactly as pointer travel would (the nearest tiled window that way, else the adjacent monitor), and the drag preview highlights it; the following key picks the zone — a direction for that edge, `Space`/`Enter` for the centre swap. `BackSpace` re-picks the target, `Escape` cancels. With `DIR` the target is preselected and one key commits |
| `--split` | `DIR COUNT` | make `COUNT` equal cells of the selected leaf along `DIR`. It stays, and the others are empty and wait for the next windows. In a split of that direction they are more children of it and share the space of the leaf. Otherwise they get a split of their own |

A window has one id from the moment that it opens until it closes: `query` and the [event stream](stream.md) give the same,
one in hex and one in decimal, and `node` takes both. An empty cell and a preselected space have an id too, in
`query -T`; a split has none.

A direction starts at the focused window and uses what is on the monitor. A window that overlaps the focused one on the
other axis comes before a diagonal one. It stays on the monitor, unless `navigation.cross_monitor` is set. `.local` keeps it
on the subspace, and `.tiled` leaves floating windows out.

A floating window can lie across outputs or partly outside of them. It belongs to the output of its centre. When its
output goes and it comes to one of another size, its box is scaled and pulled into view. It gets its old box back at home,
unless it was moved.

A `sticky` window floats, and is on each subspace that its output shows. On another subspace it has the focus when the
user gives it, or when no other window is there: then `node -c` closes it, as any window with the focus. While it is
fullscreen it stays on its subspace. `sticky=off` leaves it on the subspace where it is, and a state with a tile ends
sticky.

A receptacle (`-i`, `--split`) is an empty cell for the next window. A void (`subspace --add-void`) stays empty until it is
focused or removed.

### `subspace` — the subspaces of a monitor

A command is for the subspace named before the flags, or for the focused one; after
`-f` it is for the one that it shows.

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | focus a subspace. The other monitors show the rest of its workspace. One that nobody opened so far opens on the focused monitor |
| `-s`, `--swap` | `SEL` | swap the windows of two subspaces. The names, the order and the layout modes stay |
| `-l`, `--layout` | `tiled\|monocle\|next\|prev` | set the subspace's layout mode, or cycle it |
| `--add-void` | `[NODE_SEL]` | add a persistent empty layout region to the subspace, splitting the selected node or the focused leaf of the subspace; refused without room for two |

### `monitor` — outputs

| Flag | Args | Description |
|---|---|---|
| `-f`, `--focus` | `[SEL]` | focus a monitor |
| `-n`, `--rename` | `NAME` | rename the monitor |
| `--mode` | `WxH[@RATE[Hz]]` | set output mode; takes the nearest advertised rate within 0.5 Hz, else tries a custom mode |
| `--scale` | `FACTOR` | set output scale |
| `--pos` | `X,Y` | set output position in the layout; its floating windows keep their place on it |
| `--transform` | `VALUE` | set `normal`/`0`, `90`, `180`, `270`, `flipped`, `flipped-90`, `flipped-180`, or `flipped-270` |
| `--vrr` | `off\|on\|fullscreen` | variable refresh rate: never (default), always, or only while a fullscreen window is on this monitor. See the notes below |
| `--enabled` | `true\|false` | enable or disable the physical output |
| `--primary` | | make this monitor primary: its EDID identity comes first in the list `monitor.primary`, and the rest stays, for when it is gone. The primary hosts the lock prompt and is what shells should treat as the main monitor |
| `--mirror` | `SRC_SEL\|off` | clone `SRC_SEL` onto this output. The mirror leaves the logical layout (its subspaces migrate as on disconnect, its layer surfaces are closed and its `wl_output` is withdrawn, so clients see one monitor) and shows the source's frames letterboxed to its own mode. `off` restores it as a normal monitor. While locked a mirror stays black until the source has presented its lock-covered frame |
| `--zoom` | `+\|-\|N\|off` | show a part of the monitor `N` times larger, up to [`zoom.max`](configuration-and-features.md#zoom), or half a level more or less |

- The settings of an output in one command are checked and applied together. The last enabled output cannot be disabled, and
  `--enabled false` goes with no other flag.
- A monitor that idle or an output-power client switched off is dark, not disabled: it keeps its subspaces, takes each
  change and stays dark, also with `--enabled true`. A new mode shows when it wakes, the rest at once. The
  [event stream](stream.md#objects) has `on` for it.
- With `--vrr fullscreen` the rate is fixed while the monitor is locked, has the Overview open or is a mirror, and for a
  window that only hangs over from another monitor. Without support, `on` and `fullscreen` fail with `<CONNECTOR> has no
  variable refresh rate`. When the monitor refuses the change, it keeps the rate that it has. The log says so once, and the
  next try comes with another setting or mode, or when a fullscreen window comes or goes.
- A tool of wlr-output-management that turns adaptive sync on or off sets `on` or `off`. One that only changes something
  else leaves `fullscreen` as it is.
- A disabled output and a mirror keep their name, subspaces and windows, and are found by name, connector or identity. When
  another monitor takes the name in the meantime, the name is of that one.
- A focus on a monitor without an output (a subspace that waits for its monitor) fails with `monitor has no output`, and so does one on its
  subspaces and windows.
- An output that lies over a larger one becomes a mirror of that region. `--pos` moves it away again.

### `workspace` — a workspace on all its monitors

| Flag | Args | Description |
|---|---|---|
| `-a`, `--activate` | `NAME` | show the workspace on each monitor that has a subspace of it. The focus stays on its monitor, also when that has none |

`workspace()` in the [configuration](configuration-and-features.md#workspaces-and-monitors) says which workspaces there are
and on which monitors. No command changes that.

### `query` — read the state

| Flag | Args | Description |
|---|---|---|
| `-N`, `--nodes` | | list matching ids, one per line |
| `--subspaces` | | list matching subspace names, one per line |
| `-M`, `--monitors` | | list matching monitor names, one per line |
| `-T`, `--tree` | | dump the selected subtree as JSON |
| `-H`, `--history` | | dump focus history as JSON |
| `-S`, `--stack` | | dump stacking order as JSON |
| `-W`, `--workspaces` | | dump the workspaces as JSON, in the order of the config: `name`, and in `members` for each subspace its `subspace` id, its `monitor` (`null` for none) and `status`: `live`, `parked` (it waits for its monitor) or `unopened` |
| `--devices` | | dump the input devices as JSON: `name`, `type`, the `settings` in effect without their `input.` (only what the device has), and in `unsupported` what is set for this device or type and it lacks |
| `-m`, `-w`, `-n` | `SEL` | only what is on this monitor, workspace or node |
| `--windows` | | dump all switchable windows as JSON objects with id, app_id, title, state, layer, focus/visibility, geometry, the client's committed `content_size` (at rest Shale draws it at native size inside the box less borders: centered when smaller, clipped at the top-left when larger; only a scale animation scales it), monitor, and subspace |
| `--effects` | | dump the effect settings as JSON |
| `--perf` | | dump live frame-commit timing as JSON: uptime, frame count, fps, avg/max `wlr_scene_output_commit` time in µs, the number of visible blur nodes, where the node and every scene ancestor are enabled (`blur_nodes_active`) and how many of them sample the preblurred background cache (`blur_nodes_cached`), how often an Overview card was built again for new content of its window (`card_rebuilds`) or got another texture (`card_textures`), how often shale let go of the EGL context so that the driver frees its copies of client pixels (`context_returns`, once in 16 MB), and for each output by connector (`monitors`) its `frames_rendered`, which stands still while nothing on that output changes. `windows` has by the `id` of the [event stream](stream.md#objects) how often each window has sent new state (`commits`), without its subsurfaces: the window that keeps a monitor awake is the one that counts up |
| `--blur` | | dump blur render state as JSON: the folded global kernel (`folded_strength`, `passes`, fractional `radius`, `reach_px` sample reach), per-output background cache state (`background_cache` is true only while a visible node reads the cache) and counters (`frames`, `background_rebuilds`), and one entry per visible blur node (window or layer surface; the node and every scene ancestor enabled) with its `path` (`cached`, `cached:xray`, or `live:<reason>` — `animating`, `no-background-cache`, `cross-output`, `backdrop-in-reach`, `reduced-strength`, `layer-surface`), `blocked_by` for `backdrop-in-reach`, and `frames.live`/`frames.cached` counting frames whose damage reached the node and were re-blurred vs served from the cache. Path transitions are also logged at debug level (`shale -w`) as `blur: window 0x… (app) old -> new`. |
| `--json` | | with `-M`, emit the identity-bearing monitor object array instead of the terse name list; no effect on `-N`/`-D` (still terse) or `-T`/`-H`/`-S`/`--windows`/`--effects`/`--perf`/`--blur` (already JSON) |

`-T` without `-n` has only the tiles. A floating or fullscreen window is not in it, and the place that it keeps in the tree
does not show in any query. `query -T -n <id>` and `query -S` have it.

### `rule` — window rules

| Flag | Args | Description |
|---|---|---|
| `-a`, `--add` | `PATTERN OPT...` | add a rule; pattern is `class`, `class:instance`, or `class:instance:title` |
| `-r`, `--remove` | `INDEX\|all` | remove one rule by index, or all rules |
| `-l`, `--list` | | list active rules |

The pattern and the options are those of `rule()` ([rules](configuration-and-features.md#rules)), as `key=value`. Effects and
the border also change windows that are open.

### `config` — settings

```
shalec config <KEY> [VALUE]           # get or set, at once
shalec config -m <SEL> <KEY> [VALUE]  # for one monitor
shalec config -w <SEL> <KEY> [VALUE]  # for one workspace
shalec config -i <DEVICE> <KEY> [VALUE] # an input.* key for an input device: its name, or type:TYPE
```

The keys are in the [configuration reference](configuration-and-features.md#runtime-configuration-keys). A value for a
workspace wins over one for the monitor, then the global one. One for the name of an input device wins over
one for its type, then the global one; the device does not have to be connected.

### `wm` — shale itself

| Flag | Args | Description |
|---|---|---|
| `-q`, `--quit` | | terminate the session |
| `--bind` | `COMBO [--repeat-delay MS] [--repeat-interval MS] -- CMD...` | register a hotkey binding, matched and run by shale itself |
| `--repeat-delay` | `MS` | with `--bind`: the binding's repeat delay; `0` disables its repeat |
| `--repeat-interval` | `MS` | with `--bind`: the binding's repeat interval |
| `--unbind` | `COMBO` | remove a binding |
| `--binds` | | all active bindings as JSON: `[{"keys":"super+q","command":"node -c"}, ...]`. `keys` is the `COMBO`, `command` has the arguments with a space between them. A bind with a repeat of its own has `repeat_delay_ms` and `repeat_interval_ms` too |

**Chains and tables.** A bind has up to eight chords. `;` between them makes a chain that runs once, and `:` a
key table that stays until Escape:

```lua
-- super+w, then s; swap monitor 2/subspace 2 with monitor 1/subspace 3.
bind("super+w;s", "shalec subspace ^2/2 -s ^1/3")

-- super+w, then h/j/k/l; remain in this table for more h/j/k/l presses.
-- Escape leaves the table.
bind("super+w:h", "shalec node -f west")
bind("super+w:j", "shalec node -f south")
bind("super+w:k", "shalec node -f north")
bind("super+w:l", "shalec node -f east")
```

A chain ends after `bindings.chain_timeout_ms` without the next key. `@` before a chord binds the release of the key, with the
modifiers that are down at that moment. `~` gives the key to the client too; without it the client gets neither the press
nor the release.

**Mouse, lid and tablet mode.** A chord can end with one of these in place of a key. When a bind takes the event, no
window gets it:

| Name | When |
|---|---|
| `button_left`, `button_right`, `button_middle`, `button_side`, `button_extra`, `button_forward`, `button_back`, `button_task` | The press; `@` and `~` work as for a key |
| `scroll_up`, `scroll_down`, `scroll_left`, `scroll_right` | Each step of a wheel, or 40 units of a finger scroll. The rest of that finger movement goes to no window either |
| `lid_open`, `lid_close`, `tablet_mode_on`, `tablet_mode_off` | The change, also in a locked session. They take no modifier and no chain |

```lua
bind("super+scroll_up", "shalec subspace -f prev")
bind("button_side", "shalec overview toggle")
bind("lid_close", "latticectl lock")
```

**Gestures.** `gesture("swipe:3:left", ...)` and `wm --bind swipe:3:left -- CMD...` are the same: a gesture is in the list of
binds. It runs once, when the fingers went 80 units or the pinch changed by a fifth; a shorter one runs nothing. A gesture
in a direction that is not bound goes to the window from its start, with all of its movement, and so does a hold. Gestures
also run in the overview, so the one that opens it can close it.

**Swipes that follow the fingers.** With `gestures.follow` (off by default) three fingers to the side pull the next or the
previous workspace of the monitor in, one to one:

- It goes on when the fingers let go after the half, or fast; else it comes back. One finger more or less is a release too.
- After the last workspace comes one that is not open yet, when there is one. Where none is, the windows give a little.
- The parts of the workspace on other monitors come in at the same time. Sticky windows and scratchpads stay.
- The focus, the bars and the event stream change once, at the end. A lock, the overview, an unplug or a command that
  changes the workspace ends the swipe where it began. A key or a click after the release finds the new workspace.
- With the animation profile `none`, or one that gives `show` no time, the windows still follow the fingers, and are at their
  place at once at the release.
- A direction with a `gesture()` of its own runs that, and up and down go to the window.

A button or scroll that no bind waits for does not end a chain. In the overview, in a drag, on the lock and while a window
has the shortcuts, buttons and scrolls work without binds.

A bind fires once for a press, unless `bindings.repeat_delay_ms` is above 0. `--repeat-delay` and `--repeat-interval` set the
repeat of one bind, and `--repeat-delay 0` turns it off. Any key release, Escape in a table and a lock end a repeat.

### `scratchpad` — windows on call

```
shalec scratchpad toggle [PROFILE|last]
shalec scratchpad hide [PROFILE]
shalec scratchpad hide_focused
shalec scratchpad close [PROFILE]
shalec scratchpad cycle
shalec scratchpad list-profiles
shalec scratchpad promote [PROFILE|last]
shalec scratchpad demote [PROFILE]
shalec scratchpad move [PROFILE]
```

- A scratchpad window is in no tree. A rule with `state=scratch` puts a window there, and so does `demote`.
- One shows at a time, above all other windows. It hides when another window gets the focus.
- Its dialogs hide with it and come back with it, on the monitor where it shows. The one that had the focus gets it again.
  One that opens while they are hidden waits with them and is urgent. `node -f` on a hidden dialog shows them all.
- `toggle` starts the command of the profile (`scratchpad.profile_<NAME>`, up to 16) when it has no window yet. Names match
  in any case.
- `promote` makes the visible one a normal window of this subspace, and `toggle` then focuses it. `demote` puts the
  focused window back, under the profile that it had, else its app id. `move` does the one or the other.

### `overview` — all windows at a glance

```
shalec overview [toggle|open|close]
    [--mode workspaces|rows|switch]
    [--filter all-workspaces|current-workspace|current-app]
    [--reverse]
    [--action "node -f {}"]
shalec overview select NODE
shalec overview search TEXT
```

| Mode | What it shows |
|---|---|
| `workspaces` | On each monitor its workspaces, each as a small copy of the monitor. The current one is in the middle |
| `rows` | On each monitor the windows of all its workspaces, in rows |
| `switch` | One row of windows in the middle. Each call goes on by one, and the release of `overview.switch_release_key` chooses |

A window that is hidden or minimized has a card too, and to take it shows it again. The windows of the scratchpad have
none. The Overview also opens without a window, and stays when the last one closes.

Without `--mode` it is [`overview.arrangement`](configuration-and-features.md#scratchpad-bindings-session-and-idle).

A click takes a window, a middle click closes it, and a click beside all leaves the Overview. With small workspaces also:

- A click on a workspace beside its windows goes there.
- A window can be dragged to another workspace, on any monitor.
- The wheel and two fingers bring the next workspace to the middle when not all of them fit, and so does each key that
  moves the choice.
- Windows that cover each other, such as in `monocle` or a floating one, lie side by side.

The bar and all other layer surfaces in the layers `top` and `overlay` are above the Overview, and the pointer works on
them. A launcher that takes all keys gets them. The keys of the Overview:

| Key | What it does |
|---|---|
| Arrows, Ctrl+H/J/K/L, Tab, Shift+Tab | Move the choice |
| Enter | Takes the choice |
| Escape | Empties the search, or leaves when it is empty |
| A character | Goes to the end of the search, as `overview search` with the longer text |
| Backspace, Ctrl+Backspace | Takes the last character of the search away, or all of it |
| Another key with Super, Ctrl or Alt | Runs its bind, so the one that opened the Overview closes it with `toggle` |

In the mode `switch` nothing types: H/J/K/L move the choice without Ctrl too, and Space takes it. No window gets a key
while the Overview is open.

`--action` runs with the ID of the window for `{}`. The settings are the
[`overview.*` keys](configuration-and-features.md#scratchpad-bindings-session-and-idle).

`select` and `search` work while it is open. `select` moves the choice to the card of a window. `search` leaves only the
windows with this text in their title or app id, on top of `--filter`; with small workspaces the others stay in their
places, dark, and no key chooses them. The case of letters does not matter, in any
script: `ΌΣΟΣ` finds `όσος`. Accents do, and `ss` does not find `ß`. The choice stays when its window is found, or else goes
to the first card. An empty text ends the search, and so does the end of the Overview: the next one opens without it. A shell draws labels and a search
field from the [cards of the event stream](stream.md#objects).

### `lua` — functions of the config

```
shalec lua NAME [ARGS...]
```

Calls the function that `init.lua` or a plugin named with
[`command(NAME, function)`](configuration-and-features.md#commands). The answer is the text that it returns. An error in it, a
call that takes more than 100 ms and an unknown `NAME` are errors with status 2. No `ARGS` has a limit of its own.

## 6. JSON

Each answer has `version` and `type` at its root.

### `query -T`

```json
{
  "version": 4,
  "type": "tree",
  "root": {
    "id": "0x1c",
    "type": "leaf",
    "client": {"app_id": "foot", "title": "foot"},
    "state": "tiled",
    "flags": ["urgent"],
    "layer": "normal",
    "rectangle": {"x": 0, "y": 0, "width": 960, "height": 1080},
    "effects": {
      "opacity": 1.0,
      "corner": 8,
      "blur": true,
      "animation": {"profile": "default"}
    }
  }
}
```

Without a window, `root` is `null`. A split has `"type": "container"` with `split_type` and `children` in place of `client`,
and no `id`. `children` has two or more, from left to right or from top to bottom, and each has its `share` of the split,
for example `0.3333`. The shares of all are 1 together, unless a fullscreen window keeps its place there.

### `query --effects`

```json
{
  "version": 4,
  "type": "effects",
  "renderer": "gles2",
  "opacity": {"enabled": true, "default": 0.82},
  "blur": {"enabled": true, "strength": 7, "exclude": "", "excluded": 1},
  "corner": {"configured_radius": 8},
  "animation": {"enabled": true, "profile": "default"}
}
```

### `query -M --json`

An array of these. `enabled` is `false` for a monitor that is dark, by idle or an output-power client, and for one that is
unplugged, disabled or a mirror while a subspace waits for it. Without such a subspace those three are not in it. The
event stream tells a dark one from the others, by `on` and `connected`:

```json
{
  "version": 4,
  "type": "monitor",
  "id": "0x2",
  "name": "desk-left",
  "connector": "DP-1",
  "identity": {"make": "DEL", "model": "U2720Q", "serial": "ABC123"},
  "transform": "normal",
  "scale": 1.0000,
  "enabled": true,
  "rectangle": {"x": 0, "y": 0, "width": 3840, "height": 2160},
  "content_rectangle": {"x": 0, "y": 0, "width": 3840, "height": 2160},
  "vrr": {"supported": true, "setting": "fullscreen", "active": false}
}
```

`name` is the one that `monitor -n` or `monitor()` gave, else the connector. Use it in a script for wallpapers or a bar,
because a connector changes with the port. The primary one has `"primary": true`. A mirror has `"id": null`, `mirror_of` and
`mirror_region`.
